// Treiber fuer das 1,54"-E-Paper (SSD1681), nach dem Ablauf aus den
// Waveshare-Beispielen, Refresh mit den eingebauten Wellenformen.
#include "esp_memory_utils.h"
#include "esp_attr.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_heap_caps.h"
#include "board.h"
#include "epd.h"

static const char *TAG = "epd";
static spi_device_handle_t s_spi;
static bool s_partial_mode = false;
static int s_partial_count = 0;
static bool s_asleep = true;          // Panel im Tiefschlaf: vor dem naechsten Bild aufwecken
static uint8_t *s_last;               // zuletzt gezeigtes Bild (Basis fuer Teil-Refresh), im PSRAM
static bool s_have_last = false;

// Kleiner fester DMA-Puffer: Daten aus dem PSRAM (s_last) werden darueber
// geschickt. Sonst legt der SPI-Treiber jedes Mal einen 4-KB-Zwischenpuffer im
// knappen internen RAM an, und wenn der fehlt, stuerzt alles ab.
#define BOUNCE 512
static DMA_ATTR uint8_t s_bounce[BOUNCE];

static void spi_write(const uint8_t *data, int len, bool is_data)
{
    gpio_set_level(PIN_EPD_DC, is_data);
    gpio_set_level(PIN_EPD_CS, 0);
    bool dma_ok = esp_ptr_dma_capable(data);
    // In Bloecken senden (DMA-Grenze)
    while (len > 0) {
        int n = len > 4000 ? 4000 : len;
        const uint8_t *src = data;
        if (!dma_ok) {
            if (n > BOUNCE) n = BOUNCE;
            memcpy(s_bounce, data, n);
            src = s_bounce;
        }
        spi_transaction_t t = { .length = 8 * n, .tx_buffer = src };
        esp_err_t err = spi_device_polling_transmit(s_spi, &t);
        if (err != ESP_OK) {   // lieber ein fehlerhaftes Bild als ein Absturz
            ESP_LOGE("epd", "SPI: %s", esp_err_to_name(err));
            break;
        }
        data += n;
        len -= n;
    }
    gpio_set_level(PIN_EPD_CS, 1);
}

static void cmd(uint8_t c) { spi_write(&c, 1, false); }
static void dat(uint8_t d) { spi_write(&d, 1, true); }

// Wartet, bis das Display fertig ist (BUSY = high, solange es arbeitet).
// Achtung: Bei 100 Hz Systemtakt ist pdMS_TO_TICKS(5) = 0. Die alte Schleife hat
// deshalb gar nicht gewartet, und der naechste Befehl kam mitten ins Auffrischen.
static void wait_busy(void)
{
    esp_rom_delay_us(200);                       // BUSY braucht einen Moment, bis es steht
    int64_t until = esp_timer_get_time() + 6000000;
    while (gpio_get_level(PIN_EPD_BUSY) == 1) {
        if (esp_timer_get_time() > until) { ESP_LOGW(TAG, "Display antwortet nicht (BUSY)"); break; }
        vTaskDelay(1);                           // 1 Tick = 10 ms
    }
}

static void hw_reset(void)
{
    gpio_set_level(PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_EPD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    wait_busy();
}

static void set_window(void)
{
    // Wie im Waveshare-Beispiel: Y laeuft von 199 nach 0, dazu umgekehrte
    // Gate-Abtastung (Befehl 0x01). Ergibt zusammen normale Ausrichtung.
    cmd(0x44); dat(0); dat((EPD_W - 1) >> 3);
    cmd(0x45); dat((EPD_H - 1) & 0xFF); dat((EPD_H - 1) >> 8); dat(0); dat(0);
    cmd(0x4E); dat(0);
    cmd(0x4F); dat((EPD_H - 1) & 0xFF); dat((EPD_H - 1) >> 8);
}

// Wir nutzen die im Display gespeicherten Wellenformen (OTP). Die sind
// temperaturkompensiert und hinterlassen deutlich weniger Geisterbilder als
// eigene LUTs. Ablauf wie bei GxEPD2 fuer dieses Panel (GDEH0154D67).
static void init_panel(void)
{
    hw_reset();
    cmd(0x12);  // Software-Reset
    wait_busy();
    cmd(0x01); dat(0xC7); dat(0x00); dat(0x01);  // 200 Zeilen, Gate-Abtastung umgekehrt
    cmd(0x11); dat(0x01);                        // X aufsteigend, Y absteigend
    set_window();
    cmd(0x3C); dat(0x05);  // Rahmen weiss
    cmd(0x18); dat(0x80);  // interner Temperatursensor
    s_partial_mode = false;
    s_asleep = false;
}

static void write_ram(uint8_t reg, const uint8_t *buf)
{
    set_window();
    cmd(reg);
    spi_write(buf, EPD_BUF_SIZE, true);
}

void epd_init(void)
{
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_CS) | (1ULL << PIN_EPD_RST) | (1ULL << PIN_EPD_PWR),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&out);
    gpio_config_t in = { .pin_bit_mask = 1ULL << PIN_EPD_BUSY, .mode = GPIO_MODE_INPUT };
    gpio_config(&in);
    gpio_set_level(PIN_EPD_PWR, 0);  // Display-Versorgung an
    gpio_set_level(PIN_EPD_CS, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_EPD_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_EPD_SCK,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4096,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    spi_device_interface_config_t dev = {
        .clock_speed_hz = 20 * 1000 * 1000, .mode = 0, .spics_io_num = -1, .queue_size = 2,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &s_spi));
    s_last = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_SPIRAM);
    init_panel();
    ESP_LOGI(TAG, "E-Paper bereit");
}

void epd_show(const uint8_t *buf, bool full)
{
    // Regelmaessig ein voller Refresh, damit sich keine Reste ansammeln
    if (!full && ++s_partial_count >= 15) full = true;
    if (!s_have_last || !s_last) full = true;
    if (full) {
        s_partial_count = 0;
        init_panel();
        write_ram(0x26, buf);       // "altes" Bild = neues Bild
        write_ram(0x24, buf);
        cmd(0x22); dat(0xF7);       // Temperatur + LUT laden, Modus 1 (voll), danach aus
        cmd(0x20);
        wait_busy();
    } else {
        if (s_asleep) {
            // Aus dem Tiefschlaf: Speicher ist leer, also das vorige Bild als
            // Vergleichsbasis wieder hineinschreiben
            init_panel();
            write_ram(0x26, s_last);
        }
        if (!s_partial_mode) {
            cmd(0x3C); dat(0x80);   // Rahmen beim Teil-Refresh nicht treiben
            s_partial_mode = true;
        }
        write_ram(0x24, buf);       // neues Bild; 0x26 haelt das vorige
        cmd(0x22); dat(0xFF);       // Temperatur + LUT laden, Modus 2 (Teil-Refresh), danach Spannung aus
        cmd(0x20);
        wait_busy();
    }
    if (s_last) { memcpy(s_last, buf, EPD_BUF_SIZE); s_have_last = true; }
    // Nach jedem Bild in den Tiefschlaf, wie in den Waveshare-Beispielen. Bleibt
    // der Treiber wach, verblasst das stehende Bild mit der Zeit.
    cmd(0x10); dat(0x01);
    s_asleep = true;
    s_partial_mode = false;
}

void epd_sleep(void)
{
    if (!s_asleep) { cmd(0x10); dat(0x01); }   // Tiefschlaf; danach weckt nur ein Reset (init_panel)
    s_asleep = true;
    s_partial_mode = false;
    s_partial_count = 1000; // naechstes Bild voll
}
