#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdio.h>
typedef void* SemaphoreHandle_t; typedef void* TaskHandle_t;
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
#define EXT_RAM_BSS_ATTR
#define MALLOC_CAP_DMA 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_SPIRAM 0
#define heap_caps_malloc(n,c) malloc(n)
#define heap_caps_calloc(a,b,c) calloc(a,b)
#define heap_caps_free free
#define xSemaphoreTake(a,b) (1)
#define xSemaphoreGive(a) (1)
#define xSemaphoreCreateMutex() ((void*)1)
#define xSemaphoreCreateBinary() ((void*)1)
#define xTaskCreatePinnedToCore(...) (1)
#define ESP_LOGI(...) 
#define ESP_LOGW(...) 
#define ESP_LOGE(...) 
void vTaskDelay(int);
static inline int64_t esp_timer_get_time(void){return 0;}
typedef void* esp_qrcode_handle_t;
typedef struct { void (*display_func)(esp_qrcode_handle_t); void (*display_func_with_cb)(esp_qrcode_handle_t,void*); int max_qrcode_version, qrcode_ecc_level; void*user_data;} esp_qrcode_config_t;
#define ESP_QRCODE_CONFIG_DEFAULT() {0}
#define ESP_QRCODE_ECC_LOW 0
#define ESP_QRCODE_ECC_MED 1
#define ESP_OK 0
int esp_qrcode_get_size(esp_qrcode_handle_t); bool esp_qrcode_get_module(esp_qrcode_handle_t,int,int); int esp_qrcode_generate(esp_qrcode_config_t*,const char*);
