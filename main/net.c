#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "board.h"
#include "net.h"

static const char *TAG = "net";
static EventGroupHandle_t s_ev;
#define EV_UP BIT0
static bool s_time_ok = false;

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_ev, EV_UP);
        vTaskDelay(pdMS_TO_TICKS(2000));
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(s_ev, EV_UP);
        ESP_LOGI(TAG, "WLAN verbunden");
    }
}

bool net_wifi_start(const char *ssid, const char *pass, int timeout_ms)
{
    s_ev = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    wifi_config_t wc = {0};
    strncpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid) - 1);
    strncpy((char *)wc.sta.password, pass, sizeof(wc.sta.password) - 1);
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);  // keine Aussetzer beim Audio-Streaming
    EventBits_t b = xEventGroupWaitBits(s_ev, EV_UP, false, true, pdMS_TO_TICKS(timeout_ms));
    return b & EV_UP;
}

bool net_info(char *ip, int cap, int *rssi)
{
    esp_netif_ip_info_t info;
    wifi_ap_record_t ap;
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!n || esp_netif_get_ip_info(n, &info) != ESP_OK || !info.ip.addr || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return false;
    snprintf(ip, cap, IPSTR, IP2STR(&info.ip));
    *rssi = ap.rssi;
    return true;
}

bool net_wifi_connected(void)
{
    return s_ev && (xEventGroupGetBits(s_ev) & EV_UP);
}

static void on_sync(struct timeval *tv)
{
    s_time_ok = true;
    rtc_clock_save();
    ESP_LOGI(TAG, "Uhrzeit gestellt");
}

void net_time_start(const char *tz)
{
    setenv("TZ", tz, 1);
    tzset();
    esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    c.sync_cb = on_sync;
    esp_netif_sntp_init(&c);
}

bool net_time_valid(void)
{
    if (s_time_ok) return true;
    time_t now = time(NULL);
    return now > 1735689600;  // nach 1.1.2025 (z. B. aus der RTC)
}

// ---- RTC PCF85063 ----------------------------------------------------------
static i2c_master_dev_handle_t s_rtc;

static uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

void rtc_clock_init(i2c_master_bus_handle_t bus)
{
    i2c_device_config_t d = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = I2C_ADDR_RTC, .scl_speed_hz = 100000 };
    if (i2c_master_bus_add_device(bus, &d, &s_rtc) != ESP_OK) s_rtc = NULL;
}

void rtc_clock_load(void)
{
    if (!s_rtc) return;
    uint8_t reg = 0x04, r[7];
    if (i2c_master_transmit_receive(s_rtc, &reg, 1, r, 7, 100) != ESP_OK) return;
    if (r[0] & 0x80) return;  // Oszillator war gestoppt: Zeit ungueltig
    struct tm t = {0};
    t.tm_sec = bcd2bin(r[0] & 0x7F);
    t.tm_min = bcd2bin(r[1] & 0x7F);
    t.tm_hour = bcd2bin(r[2] & 0x3F);
    t.tm_mday = bcd2bin(r[3] & 0x3F);
    t.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
    t.tm_year = bcd2bin(r[6]) + 100;
    // RTC laeuft in UTC
    char *old = getenv("TZ");
    char saved[64] = {0};
    if (old) strncpy(saved, old, sizeof(saved) - 1);
    setenv("TZ", "UTC0", 1);
    tzset();
    time_t epoch = mktime(&t);
    if (saved[0]) setenv("TZ", saved, 1); else unsetenv("TZ");
    tzset();
    if (epoch > 1735689600) {
        struct timeval tv = { .tv_sec = epoch };
        settimeofday(&tv, NULL);
        ESP_LOGI(TAG, "Uhrzeit aus der RTC geladen");
    }
}

void rtc_clock_save(void)
{
    if (!s_rtc) return;
    time_t now = time(NULL);
    struct tm t;
    gmtime_r(&now, &t);
    uint8_t w[8] = { 0x04, bin2bcd(t.tm_sec), bin2bcd(t.tm_min), bin2bcd(t.tm_hour), bin2bcd(t.tm_mday),
                     (uint8_t)t.tm_wday, bin2bcd(t.tm_mon + 1), bin2bcd(t.tm_year % 100) };
    i2c_master_transmit(s_rtc, w, sizeof(w), 100);
}
