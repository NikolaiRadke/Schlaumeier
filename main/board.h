// Pinbelegung Waveshare ESP32-S3-ePaper-1.54 V2
// Quelle: Waveshare-Wiki und die ESP-IDF-Beispiele (V2) des Herstellers.
#pragma once
#include "driver/gpio.h"

// E-Paper (SPI, 200x200, SSD1681)
#define PIN_EPD_DC      GPIO_NUM_10
#define PIN_EPD_CS      GPIO_NUM_11
#define PIN_EPD_SCK     GPIO_NUM_12
#define PIN_EPD_MOSI    GPIO_NUM_13
#define PIN_EPD_RST     GPIO_NUM_9
#define PIN_EPD_BUSY    GPIO_NUM_8
#define PIN_EPD_PWR     GPIO_NUM_6    // low = an

// Audio (ES8311)
#define PIN_AUDIO_PWR   GPIO_NUM_42   // low = an
#define PIN_I2S_MCLK    GPIO_NUM_14
#define PIN_I2S_BCLK    GPIO_NUM_15
#define PIN_I2S_WS      GPIO_NUM_38
#define PIN_I2S_DOUT    GPIO_NUM_45   // ESP -> Codec (Lautsprecher)
#define PIN_I2S_DIN     GPIO_NUM_16   // Codec -> ESP (Mikrofon)
#define PIN_PA_EN       GPIO_NUM_46   // Verstaerker

// SD-Karte (SDMMC, 1 Bit), freiwillig: nur fuer MP3s
#define PIN_SD_CLK      GPIO_NUM_39
#define PIN_SD_CMD      GPIO_NUM_41
#define PIN_SD_D0       GPIO_NUM_40

// I2C (ES8311, RTC PCF85063, SHTC3)
#define PIN_I2C_SDA     GPIO_NUM_47
#define PIN_I2C_SCL     GPIO_NUM_48
#define I2C_ADDR_RTC    0x51

// Tasten und Akku
#define PIN_BTN_BOOT    GPIO_NUM_0
#define PIN_BTN_PWR     GPIO_NUM_18
#define PIN_VBAT_PWR    GPIO_NUM_17   // high = Akku-Selbsthaltung an
#define PIN_VBAT_ADC    GPIO_NUM_4

#define EPD_W 200
#define EPD_H 200
