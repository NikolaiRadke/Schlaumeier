// Wake Word "Schlaumeier" oder ein eigenes Wort per microWakeWord (mww.cc), wahlweise
// "Hallo ESP" und "Hi ESP" mit ESP-SR (WakeNet10), jeweils hinter dem Audio-Frontend von ESP-SR.
// Das Frontend bekommt Mikrofon + Lautsprecher-Referenz ("MR") und
// unterdrueckt damit auch das eigene Echo.
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_afe_sr_models.h"
#include "esp_afe_config.h"
#include "esp_wn_models.h"
#include "model_path.h"
#include "audio.h"
#include "wake.h"
#include "storage.h"
#include "mww.h"
#include "config.h"
#include "lang.h"

// Eigenes Wake Word (microWakeWord) liegt im Flash-Speicher (per Konfigseite)
#define MWW_MODEL DATA_ROOT "/wakeword.tflite"
#define MWW_JSON  DATA_ROOT "/wakeword.json"
static const char *s_builtin = "Hallo ESP";   // eingebautes Wort, das gerade aktiv ist

static const char *TAG = "wake";
static const esp_afe_sr_iface_t *s_afe;
static esp_afe_sr_data_t *s_data;
static wake_cb_t s_on_wake;
static stream_cb_t s_on_audio;
static volatile bool s_listening = true;
static volatile bool s_streaming = false;
static bool s_mww = false;          // "Schlaumeier" oder eigenes Wort aktiv
static bool s_was_off = true;       // zuhoeren war aus: Erkenner neu aufwaermen

static float s_wn_base;             // Schwelle von WakeNet ohne Regler, 0 = unbekannt

static volatile bool s_pause, s_feed_idle, s_fetch_idle;

static void feed_task(void *arg)
{
    int chunk = s_afe->get_feed_chunksize(s_data);
    int ch = s_afe->get_feed_channel_num(s_data);
    int16_t *buf = heap_caps_malloc(chunk * ch * sizeof(int16_t), MALLOC_CAP_INTERNAL);
    ESP_LOGI(TAG, "Frontend: %d Samples x %d Kanaele", chunk, ch);
    for (;;) {
        s_feed_idle = s_pause;
        if (s_pause) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        if (audio_read(buf, chunk) == chunk) s_afe->feed(s_data, buf);
        else vTaskDelay(1);
    }
}

static void set_sensitivity(int level)
{
    if (s_mww) { mww_set_sensitivity(level); return; }
    if (s_wn_base <= 0 || s_wn_base >= 1) return;
    if (!level) { s_afe->reset_wakenet_threshold(s_data, 1); return; }
    float t = mww_threshold(s_wn_base, level);
    t = t < 0.4f ? 0.4f : t > 0.9999f ? 0.9999f : t;   // mehr erlaubt WakeNet nicht
    int ok = s_afe->set_wakenet_threshold(s_data, 1, t);
    ESP_LOGI(TAG, "Empfindlichkeit %d, Schwelle %.3f statt %.3f%s", level, t, s_wn_base, ok == 1 ? "" : " (abgelehnt)");
}

// Das Frontend verraet die Schwelle nicht, deshalb das Modell kurz selbst fragen
static float wakenet_threshold(const char *name, det_mode_t mode)
{
    const esp_wn_iface_t *wn = name ? esp_wn_handle_from_name(name) : NULL;
    model_iface_data_t *m = wn ? wn->create(name, mode) : NULL;
    if (!m) return 0;
    float t = wn->get_det_threshold(m, 1);
    wn->destroy(m);
    return t;
}

static void fetch_task(void *arg)
{
    int level = 0;
    for (;;) {
        // Regler auf der Einrichtungsseite: gilt sofort. Nur hier, weil auch nur hier erkannt wird.
        if (level != g_cfg.empfindlichkeit) set_sensitivity(level = g_cfg.empfindlichkeit);
        s_fetch_idle = s_pause;
        if (s_pause) { s_was_off = true; vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        afe_fetch_result_t *res = s_afe->fetch(s_data);
        if (!res || res->ret_value == ESP_FAIL || s_pause) continue;
        bool listen = s_listening && !s_streaming;
        if (s_mww) {
            // Eigenes Wort: das aufbereitete Signal (Echo und Rauschen gefiltert) pruefen
            if (!listen) s_was_off = true;
            else if (res->data) {
                if (s_was_off) { mww_reset(); s_was_off = false; }
                if (mww_feed(res->data, res->data_size / sizeof(int16_t))) {
                    ESP_LOGI(TAG, "Wake Word erkannt");
                    if (s_on_wake) s_on_wake();
                }
            }
        } else if (res->wakeup_state == WAKENET_DETECTED && listen) {
            ESP_LOGI(TAG, "Wake Word erkannt");
            if (s_on_wake) s_on_wake();
        }
        if (s_streaming && s_on_audio && res->data) {
            s_on_audio(res->data, res->data_size / sizeof(int16_t));
        }
    }
}

bool wake_init(wake_cb_t on_wake, stream_cb_t on_audio)
{
    s_on_wake = on_wake;
    s_on_audio = on_audio;
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) {
        ESP_LOGE(TAG, "Keine Sprachmodelle in der Partition 'model'");
        return false;
    }
    // "eigenes": das hochgeladene Wort, ohne Datei "Schlaumeier" auf Deutsch, sonst "Hi ESP".
    // Mit microWakeWord braucht das Frontend kein WakeNet (spart Speicher).
    bool own = !strcmp(g_cfg.wakeword, "eigenes");
    s_mww = own && mww_load(MWW_MODEL, MWW_JSON);
    if (!s_mww && (!strcmp(g_cfg.wakeword, "schlaumeier") || (own && lang() == LANG_DE))) s_mww = mww_load_builtin();
    afe_config_t *cfg = afe_config_init("MR", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    // Eingebautes Wort: wie eingestellt, sonst Deutsch "Hallo ESP", andere Sprachen "Hi ESP"
    bool hi = !strcmp(g_cfg.wakeword, "hi_esp") ||
              (strcmp(g_cfg.wakeword, "hallo_esp") && lang() != LANG_DE);
    cfg->wakenet_model_name = esp_srmodel_filter(models, ESP_WN_PREFIX, hi ? "hiesp" : "halloesp");
    if (!cfg->wakenet_model_name) cfg->wakenet_model_name = esp_srmodel_filter(models, ESP_WN_PREFIX, hi ? "halloesp" : "hiesp");
    if (!cfg->wakenet_model_name) cfg->wakenet_model_name = esp_srmodel_filter(models, ESP_WN_PREFIX, NULL);
    cfg->wakenet_model_name_2 = NULL;   // sonst laedt das Frontend das zweite Modell gleich mit
    s_builtin = cfg->wakenet_model_name && strstr(cfg->wakenet_model_name, "halloesp") ? "Hallo ESP" : "Hi ESP";
    cfg->wakenet_init = !s_mww;
    cfg->wakenet_mode = DET_MODE_90;
    if (!s_mww) s_wn_base = wakenet_threshold(cfg->wakenet_model_name, cfg->wakenet_mode);
    cfg->aec_init = true;
    cfg->vad_init = false;
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    cfg->afe_perferred_core = 1;
    if (s_mww) ESP_LOGI(TAG, "Wake Word: %s", mww_name());
    else ESP_LOGI(TAG, "Wake-Word-Modell: %s", cfg->wakenet_model_name ? cfg->wakenet_model_name : "(keins)");
    s_afe = esp_afe_handle_from_config(cfg);
    s_data = s_afe->create_from_config(cfg);
    afe_config_free(cfg);
    if (!s_data) return false;
    xTaskCreatePinnedToCore(feed_task, "afe_feed", 4096, NULL, 6, NULL, 0);
    xTaskCreatePinnedToCore(fetch_task, "afe_fetch", 6144, NULL, 6, NULL, 1);
    return true;
}

bool wake_ready(void) { return s_data != NULL; }

void wake_pause(bool on)
{
    if (!s_data || on == s_pause) return;
    if (on) {
        s_pause = true;
        for (int i = 0; i < 50 && !s_feed_idle; i++) vTaskDelay(pdMS_TO_TICKS(10));
    } else {
        if (s_fetch_idle && s_feed_idle) s_afe->reset_buffer(s_data);   // alten Ton vergessen
        s_pause = false;
    }
}

void wake_set_listening(bool on) { s_listening = on; }
void wake_set_streaming(bool on) { s_streaming = on; }
const char *wake_word_name(void) { return s_mww ? mww_name() : s_builtin; }
