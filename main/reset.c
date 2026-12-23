#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "board.h"
#include "storage.h"
#include "ui.h"
#include "reset.h"

static const char *TAG = "reset";

static void finish(void)
{
    ui_reset_running();
    ui_wait_shown(6000);
    storage_erase();
    // Zuletzt der NVS: darin steht die Merke, dass der Reset noch laeuft
    esp_err_t err = nvs_flash_erase();
    ESP_LOGW(TAG, "Werksreset fertig (%s), Neustart", esp_err_to_name(err));
    while (!gpio_get_level(PIN_BTN_BOOT) || !gpio_get_level(PIN_BTN_PWR)) vTaskDelay(pdMS_TO_TICKS(20));
    esp_restart();
}

void factory_reset(void)
{
    ESP_LOGW(TAG, "Werksreset");
    nvs_handle_t h;
    if (nvs_open("reset", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "run", 1);
        nvs_commit(h);
        nvs_close(h);
    }
    finish();
}

void factory_reset_resume(void)
{
    nvs_handle_t h;
    uint8_t run = 0;
    if (nvs_open("reset", NVS_READONLY, &h) != ESP_OK) return;
    nvs_get_u8(h, "run", &run);
    nvs_close(h);
    if (run) {
        ESP_LOGW(TAG, "Der letzte Werksreset wurde unterbrochen, mache weiter");
        finish();
    }
}
