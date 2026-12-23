// Audio ueber den ES8311: I2S-Vollduplex mit 16 kHz, 16 Bit, Stereo.
// Im Aufnahmekanal liegt links das Mikrofon und rechts die DAC-Referenz,
// die das Audio-Frontend fuer die Echounterdrueckung braucht.
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"
#include "freertos/semphr.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8311_codec.h"
#include "board.h"
#include "audio.h"
#include "config.h"

static const char *TAG = "audio";

static i2s_chan_handle_t s_tx, s_rx;
static esp_codec_dev_handle_t s_dev;
static StreamBufferHandle_t s_play;
static SemaphoreHandle_t s_write_lock;
static volatile int64_t s_last_audio_us;
static int s_volume = 70;
static SemaphoreHandle_t s_dev_lock;    // Schreiben gegen Umstellen der Abtastrate
static int s_rate = AUDIO_RATE;
static volatile bool s_music;
static float s_music_boost = 1.0f, s_music_gain = 1.0f;

#define VOL_DB_MIN (-30.0f)
#define VOL_DB_MAX 15.0f
#define PLAY_BUF_BYTES (AUDIO_RATE * 2 * 20)   // 20 s Puffer im PSRAM
#define PLAY_CHUNK 256

static void player_task(void *arg)
{
    int16_t mono[PLAY_CHUNK];
    int16_t stereo[PLAY_CHUNK * 2];
    for (;;) {
        size_t got = xStreamBufferReceive(s_play, mono, sizeof(mono), pdMS_TO_TICKS(50));
        if (got == 0) continue;
        int n = got / 2;
        for (int i = 0; i < n; i++) {
            stereo[2 * i] = mono[i];
            stereo[2 * i + 1] = mono[i];
        }
        xSemaphoreTake(s_dev_lock, portMAX_DELAY);
        esp_codec_dev_write(s_dev, stereo, n * 4);
        xSemaphoreGive(s_dev_lock);
        s_last_audio_us = esp_timer_get_time();
    }
}

bool audio_init(i2c_master_bus_handle_t bus)
{
    gpio_config_t pwr = { .pin_bit_mask = 1ULL << PIN_AUDIO_PWR, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&pwr);
    gpio_set_level(PIN_AUDIO_PWR, 0);  // Audio-Versorgung an
    vTaskDelay(pdMS_TO_TICKS(20));

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear_after_cb = true;   // ohne Daten Stille ausgeben
    chan.dma_frame_num = 256;
    ESP_ERROR_CHECK(i2s_new_channel(&chan, &s_tx, &s_rx));
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_WS,
            .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN,
        },
    };
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx, &std));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx, &std));
    ESP_ERROR_CHECK(i2s_channel_enable(s_tx));
    ESP_ERROR_CHECK(i2s_channel_enable(s_rx));

    audio_codec_i2c_cfg_t i2c_cfg = { .port = 0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = bus };
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    const audio_codec_gpio_if_t *gpio_if = audio_codec_new_gpio();
    audio_codec_i2s_cfg_t i2s_cfg = { .port = I2S_NUM_0, .rx_handle = s_rx, .tx_handle = s_tx };
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&i2s_cfg);
    es8311_codec_cfg_t es = {
        .ctrl_if = ctrl,
        .gpio_if = gpio_if,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_BOTH,
        .pa_pin = PIN_PA_EN,
        .pa_reverted = false,
        .master_mode = false,
        .use_mclk = true,
        .no_dac_ref = false,   // rechter Aufnahmekanal = Lautsprechersignal
        .hw_gain = { .pa_voltage = 5.0, .codec_dac_voltage = 3.3, .pa_gain = 6 },
    };
    const audio_codec_if_t *codec = es8311_codec_new(&es);
    if (!ctrl || !data || !codec) {
        ESP_LOGE(TAG, "ES8311 nicht gefunden");
        return false;
    }
    esp_codec_dev_cfg_t dev = { .dev_type = ESP_CODEC_DEV_TYPE_IN_OUT, .codec_if = codec, .data_if = data };
    s_dev = esp_codec_dev_new(&dev);
    esp_codec_dev_sample_info_t fs = { .bits_per_sample = 16, .channel = 2, .sample_rate = AUDIO_RATE };
    if (esp_codec_dev_open(s_dev, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Codec laesst sich nicht oeffnen");
        return false;
    }
    esp_codec_dev_set_in_gain(s_dev, g_cfg.mikro_db);
    // Eigene Lautstaerkekurve: Die Standardkurve reicht nur bis 0 dB, und die
    // Sprachausgabe von OpenAI ist recht leise gepegelt. Hier geht 100 bis
    // +15 dB, 70 liegt etwa bei +2 dB (vorher -15 dB).
    static esp_codec_dev_vol_map_t vmap[] = { { .vol = 1, .db_value = VOL_DB_MIN }, { .vol = 100, .db_value = VOL_DB_MAX } };
    esp_codec_dev_vol_curve_t curve = { .vol_map = vmap, .count = 2 };
    esp_codec_dev_set_vol_curve(s_dev, &curve);
    audio_set_volume(s_volume);

    uint8_t *storage = heap_caps_malloc(PLAY_BUF_BYTES + 1, MALLOC_CAP_SPIRAM);
    StaticStreamBuffer_t *sb = heap_caps_malloc(sizeof(StaticStreamBuffer_t), MALLOC_CAP_INTERNAL);
    s_play = xStreamBufferCreateStatic(PLAY_BUF_BYTES, 2, storage, sb);
    s_write_lock = xSemaphoreCreateMutex();
    s_dev_lock = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(player_task, "player", 4096, NULL, 7, NULL, 1);
    ESP_LOGI(TAG, "Audio bereit");
    return true;
}

int audio_read(int16_t *frames, int n_frames)
{
    if (esp_codec_dev_read(s_dev, frames, n_frames * 4) != ESP_CODEC_DEV_OK) return 0;
    return n_frames;
}

static void play(const int16_t *pcm, int samples)
{
    xSemaphoreTake(s_write_lock, portMAX_DELAY);
    const uint8_t *p = (const uint8_t *)pcm;
    size_t left = samples * 2;
    while (left) {
        size_t sent = xStreamBufferSend(s_play, p, left, pdMS_TO_TICKS(2000));
        if (sent == 0) break;  // Puffer voll und haengt: verwerfen
        p += sent;
        left -= sent;
    }
    s_last_audio_us = esp_timer_get_time();
    xSemaphoreGive(s_write_lock);
}

void audio_play(const int16_t *pcm, int samples)
{
    if (!s_music) play(pcm, samples);
}

// Lineare Interpolation 24 kHz -> 16 kHz (Faktor 1,5), Zustand ueber Bloecke hinweg
static float s_rs_pos = 0.0f;
static int16_t s_rs_prev = 0;

void audio_play_reset_resampler(void)
{
    s_rs_pos = 0.0f;
    s_rs_prev = 0;
}

void audio_play_24k(const int16_t *pcm, int samples)
{
    int16_t out[256];
    int o = 0;
    // Position relativ zu pcm[0]; -1 bedeutet s_rs_prev
    while (s_rs_pos < samples - 1) {
        int i = (int)floorf(s_rs_pos);
        float frac = s_rs_pos - i;
        int16_t a = i < 0 ? s_rs_prev : pcm[i];
        int16_t b = pcm[i + 1];
        out[o++] = (int16_t)(a + (b - a) * frac);
        if (o == 256) { audio_play(out, o); o = 0; }
        s_rs_pos += 1.5f;
    }
    if (o) audio_play(out, o);
    s_rs_prev = pcm[samples - 1];
    s_rs_pos -= samples;   // relativ zum naechsten Block
}

int audio_resample_16_to_24(const int16_t *in, int n, int16_t *out, int out_max)
{
    // 2 Eingangs-Samples -> 3 Ausgangs-Samples
    int o = 0;
    for (int i = 0; i + 1 < n && o + 3 <= out_max; i += 2) {
        int16_t a = in[i], b = in[i + 1];
        int16_t c = (i + 2 < n) ? in[i + 2] : b;
        out[o++] = a;
        out[o++] = (int16_t)((a + 2 * (int)b) / 3);   // bei 2/3
        out[o++] = (int16_t)((2 * (int)b + c) / 3);   // bei 4/3
    }
    return o;
}

void audio_stop(void)
{
    xSemaphoreTake(s_write_lock, portMAX_DELAY);
    xStreamBufferReset(s_play);
    xSemaphoreGive(s_write_lock);
}

bool audio_is_playing(void)
{
    if (xStreamBufferBytesAvailable(s_play) > 0) return true;
    // Nachlauf fuer den DMA-Puffer und den Raumhall
    return esp_timer_get_time() - s_last_audio_us < 350000;
}

void audio_wait_done(int timeout_ms)
{
    int waited = 0;
    while (audio_is_playing() && waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(20));
        waited += 20;
    }
}

void audio_set_volume(int vol)
{
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    s_volume = vol;
    if (!s_dev) return;
    if (s_music && vol > 0) {
        // MP3s sind viel lauter gepegelt als die Sprachausgabe: 6 dB weniger. Ueber 2 dB
        // wuerde der Codec verzerren, den Rest uebernimmt der Begrenzer in audio_music_write.
        float db = VOL_DB_MIN + (vol - 1) * (VOL_DB_MAX - VOL_DB_MIN) / 99.0f - 6.0f;
        float dac = db > 2.0f ? 2.0f : db < VOL_DB_MIN ? VOL_DB_MIN : db;
        s_music_boost = powf(10.0f, (db - dac) / 20.0f);
        vol = 1 + (int)lroundf((dac - VOL_DB_MIN) * 99.0f / (VOL_DB_MAX - VOL_DB_MIN));
    }
    esp_codec_dev_set_out_vol(s_dev, vol);
}

// ---- Musik ----------------------------------------------------------------------------
static bool set_rate(int hz)
{
    if (hz == s_rate) return true;
    vTaskDelay(pdMS_TO_TICKS(60));      // was noch im DMA-Puffer steckt, ausspielen
    xSemaphoreTake(s_dev_lock, portMAX_DELAY);
    esp_codec_dev_close(s_dev);
    esp_codec_dev_sample_info_t fs = { .bits_per_sample = 16, .channel = 2, .sample_rate = hz };
    bool ok = esp_codec_dev_open(s_dev, &fs) == ESP_CODEC_DEV_OK;
    if (ok) s_rate = hz;
    else ESP_LOGE(TAG, "%d Hz gehen nicht", hz);
    xSemaphoreGive(s_dev_lock);
    return ok;
}

void audio_music_begin(void)
{
    audio_wait_done(1500);              // Klick oder Ansage noch ausspielen
    s_music = true;
    s_music_gain = 0.0f;                // weich einblenden
    audio_set_volume(s_volume);
}

bool audio_music_rate(int hz)
{
    if (hz == s_rate) return true;
    while (audio_music_buffered() > 0) vTaskDelay(1);
    return set_rate(hz);
}

int audio_music_buffered(void) { return xStreamBufferBytesAvailable(s_play) / 2; }

void audio_music_write(const int16_t *pcm, int samples)
{
    // Begrenzer: je Block so weit herunterregeln, dass nichts uebersteuert, danach langsam zurueck
    int peak = 1;
    for (int i = 0; i < samples; i++) { int a = abs(pcm[i]); if (a > peak) peak = a; }
    float want = s_music_boost;
    if (peak * want > 32000.0f) want = 32000.0f / peak;
    float from = s_music_gain, to = want < from ? want : from + (want - from) * 0.15f;
    int16_t out[256];
    int k = 0;
    int ramp = samples < 128 ? samples : 128;
    for (int i = 0; i < samples; i++) {
        float g = i < ramp ? from + (to - from) * i / ramp : to;
        float v = pcm[i] * g;
        out[k++] = v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int16_t)v;
        if (k == 256) { play(out, k); k = 0; }
    }
    if (k) play(out, k);
    s_music_gain = to;
}

void audio_music_end(void)
{
    if (!s_music) return;
    audio_stop();
    set_rate(AUDIO_RATE);
    s_music = false;
    audio_set_volume(s_volume);
}

int audio_get_volume(void) { return s_volume; }

static void tone(float freq, int ms, float amp)
{
    int n = AUDIO_RATE * ms / 1000;
    int16_t buf[256];
    int k = 0;
    for (int i = 0; i < n; i++) {
        float env = 1.0f;
        int fade = AUDIO_RATE / 200;  // 5 ms Ein- und Ausblenden
        if (i < fade) env = (float)i / fade;
        if (n - i < fade) env = (float)(n - i) / fade;
        buf[k++] = (int16_t)(amp * env * 32767.0f * sinf(2.0f * (float)M_PI * freq * i / AUDIO_RATE));
        if (k == 256) { audio_play(buf, k); k = 0; }
    }
    if (k) audio_play(buf, k);
}

static void silence(int ms)
{
    int16_t z[256] = {0};
    int n = AUDIO_RATE * ms / 1000;
    while (n > 0) { int m = n > 256 ? 256 : n; audio_play(z, m); n -= m; }
}

void audio_tone(tone_t t)
{
    switch (t) {
        case TONE_WAKE:  tone(660, 70, 0.35f); tone(990, 90, 0.35f); break;
        case TONE_DONE:  tone(880, 60, 0.25f); tone(587, 80, 0.25f); break;
        case TONE_ERROR: tone(300, 180, 0.35f); silence(60); tone(250, 220, 0.35f); break;
        case TONE_LIMIT: tone(523, 120, 0.3f); tone(392, 120, 0.3f); tone(262, 200, 0.3f); break;
        case TONE_CLICK: tone(1320, 30, 0.25f); break;                                   // Tastendruck
        case TONE_BYE:   tone(988, 70, 0.3f); tone(784, 70, 0.3f); tone(523, 140, 0.3f); break;   // "Tschuess"
        case TONE_CLOSE: tone(494, 60, 0.18f); break;                                    // Rueckfragefenster zu
        case TONE_ALARM:
            for (int i = 0; i < 4; i++) { tone(1047, 120, 0.45f); silence(80); tone(1047, 120, 0.45f); silence(350); }
            break;
    }
}
