// microWakeWord auf dem ESP32-S3, nach dem Vorbild der ESPHome-Komponente
// micro_wake_word: Merkmale alle 10 ms (40 Werte, micro_speech-Frontend),
// Streaming-Modell rechnet alle 30 ms, erkannt wird, wenn der Mittelwert
// der letzten Wahrscheinlichkeiten ueber der Schwelle liegt.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "frontend.h"
#include "frontend_util.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_resource_variable.h"
#include "tensorflow/lite/micro/micro_allocator.h"
#include "mww.h"

static const char *TAG = "mww";

#define FEATURES       40
#define VAR_ARENA_SIZE 1024
#define MAX_WINDOW     20
#define WARMUP_SLICES  100     // nach Start/Reset erst 1 s Merkmale sammeln

static FrontendConfig s_fcfg;
static FrontendState s_fstate;
static uint8_t *s_model;
static uint8_t *s_arena, *s_var_arena;
static size_t s_arena_size;
static tflite::MicroMutableOpResolver<20> s_ops;
static tflite::MicroInterpreter *s_interp;
static tflite::MicroResourceVariables *s_mrv;
static uint8_t s_cutoff = 247;          // 0..255
static int s_window = 5;
static uint8_t s_probs[MAX_WINDOW];
static int s_prob_idx, s_stride_step, s_ignore = -WARMUP_SLICES;
static bool s_ready;
static char s_name[32] = "Schlaumeier";

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = NULL;
    if (n > 0 && n < 2 * 1024 * 1024) {
        // 16-Byte-Ausrichtung fuer das FlatBuffer-Modell
        buf = (uint8_t *)heap_caps_aligned_alloc(16, n + 1, MALLOC_CAP_SPIRAM);
        if (buf && fread(buf, 1, n, f) == (size_t)n) { buf[n] = 0; if (len) *len = n; }
        else { free(buf); buf = NULL; }
    }
    fclose(f);
    return buf;
}

static bool register_ops(void)
{
    return s_ops.AddCallOnce() == kTfLiteOk && s_ops.AddVarHandle() == kTfLiteOk &&
           s_ops.AddReshape() == kTfLiteOk && s_ops.AddReadVariable() == kTfLiteOk &&
           s_ops.AddStridedSlice() == kTfLiteOk && s_ops.AddConcatenation() == kTfLiteOk &&
           s_ops.AddAssignVariable() == kTfLiteOk && s_ops.AddConv2D() == kTfLiteOk &&
           s_ops.AddMul() == kTfLiteOk && s_ops.AddAdd() == kTfLiteOk && s_ops.AddMean() == kTfLiteOk &&
           s_ops.AddFullyConnected() == kTfLiteOk && s_ops.AddLogistic() == kTfLiteOk &&
           s_ops.AddQuantize() == kTfLiteOk && s_ops.AddDepthwiseConv2D() == kTfLiteOk &&
           s_ops.AddAveragePool2D() == kTfLiteOk && s_ops.AddMaxPool2D() == kTfLiteOk &&
           s_ops.AddPad() == kTfLiteOk && s_ops.AddPack() == kTfLiteOk && s_ops.AddSplitV() == kTfLiteOk;
}

static void read_manifest(const char *json_path, size_t *arena)
{
    size_t len = 0;
    char *txt = (char *)read_file(json_path, &len);
    if (!txt) { ESP_LOGW(TAG, "%s fehlt, nehme Standardwerte", json_path); return; }
    cJSON *j = cJSON_Parse(txt);
    free(txt);
    if (!j) { ESP_LOGW(TAG, "%s ist kein gueltiges JSON", json_path); return; }
    const cJSON *ww = cJSON_GetObjectItemCaseSensitive(j, "wake_word");
    if (cJSON_IsString(ww)) snprintf(s_name, sizeof(s_name), "%s", ww->valuestring);
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "micro");
    if (m) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(m, "probability_cutoff");
        if (cJSON_IsNumber(v)) s_cutoff = (uint8_t)(v->valuedouble * 255.0 + 0.5);
        v = cJSON_GetObjectItemCaseSensitive(m, "sliding_window_size");
        if (cJSON_IsNumber(v)) s_window = v->valueint;
        v = cJSON_GetObjectItemCaseSensitive(m, "tensor_arena_size");
        if (cJSON_IsNumber(v)) *arena = v->valueint;
    }
    if (s_window < 1) s_window = 1;
    if (s_window > MAX_WINDOW) s_window = MAX_WINDOW;
    cJSON_Delete(j);
}

static bool make_interpreter(size_t arena_size)
{
    s_arena_size = (arena_size + 15) & ~15;
    s_arena = (uint8_t *)heap_caps_aligned_alloc(16, s_arena_size, MALLOC_CAP_SPIRAM);
    if (!s_arena) return false;
    tflite::MicroAllocator *ma = tflite::MicroAllocator::Create(s_var_arena, VAR_ARENA_SIZE);
    s_mrv = tflite::MicroResourceVariables::Create(ma, 20);
    s_interp = new tflite::MicroInterpreter(tflite::GetModel(s_model), s_ops, s_arena, s_arena_size, s_mrv);
    if (s_interp->AllocateTensors() == kTfLiteOk) return true;
    delete s_interp;
    s_interp = NULL;
    heap_caps_free(s_arena);
    s_arena = NULL;
    return false;
}

extern "C" bool mww_load(const char *tflite_path, const char *json_path)
{
    size_t len = 0, arena = 30000;
    s_model = read_file(tflite_path, &len);
    if (!s_model) { ESP_LOGI(TAG, "kein eigenes Modell (%s)", tflite_path); return false; }
    read_manifest(json_path, &arena);
    if (tflite::GetModel(s_model)->version() != TFLITE_SCHEMA_VERSION) {
        ESP_LOGE(TAG, "Modell hat falsches Format");
        return false;
    }
    if (!register_ops()) { ESP_LOGE(TAG, "Operationen nicht registriert"); return false; }
    s_var_arena = (uint8_t *)heap_caps_aligned_alloc(16, VAR_ARENA_SIZE, MALLOC_CAP_SPIRAM);
    if (!s_var_arena) return false;
    // Arena-Groesse aus der Beschreibung, notfalls mehr (je nach Bibliotheksversion)
    if (!make_interpreter(arena) && !make_interpreter(arena * 3 / 2) && !make_interpreter(arena * 2)) {
        ESP_LOGE(TAG, "Modell passt nicht in den Speicher");
        return false;
    }
    TfLiteTensor *in = s_interp->input(0), *out = s_interp->output(0);
    if (in->dims->size != 3 || in->dims->data[2] != FEATURES || in->type != kTfLiteInt8 ||
        out->type != kTfLiteUInt8) {
        ESP_LOGE(TAG, "Modell hat unerwartete Ein- oder Ausgaenge");
        return false;
    }
    // Merkmal-Erzeugung wie beim Training (ESPHome preprocessor_settings.h)
    FrontendFillConfigWithDefaults(&s_fcfg);
    s_fcfg.window.size_ms = 30;
    s_fcfg.window.step_size_ms = 10;
    s_fcfg.filterbank.num_channels = FEATURES;
    s_fcfg.filterbank.lower_band_limit = 125.0f;
    s_fcfg.filterbank.upper_band_limit = 7500.0f;
    s_fcfg.noise_reduction.smoothing_bits = 10;
    s_fcfg.noise_reduction.even_smoothing = 0.025f;
    s_fcfg.noise_reduction.odd_smoothing = 0.06f;
    s_fcfg.noise_reduction.min_signal_remaining = 0.05f;
    s_fcfg.pcan_gain_control.enable_pcan = 1;
    s_fcfg.pcan_gain_control.strength = 0.95f;
    s_fcfg.pcan_gain_control.offset = 80.0f;
    s_fcfg.pcan_gain_control.gain_bits = 21;
    s_fcfg.log_scale.enable_log = 1;
    s_fcfg.log_scale.scale_shift = 6;
    if (!FrontendPopulateState(&s_fcfg, &s_fstate, 16000)) { ESP_LOGE(TAG, "Frontend-Fehler"); return false; }
    mww_reset();
    s_ready = true;
    ESP_LOGI(TAG, "Wake Word \"%s\" geladen (%u Bytes, Schwelle %.2f, Fenster %d, Arena %u)",
             s_name, (unsigned)len, s_cutoff / 255.0f, s_window, (unsigned)s_arena_size);
    return true;
}

extern "C" void mww_reset(void)
{
    memset(s_probs, 0, sizeof(s_probs));
    s_ignore = -WARMUP_SLICES;
}

extern "C" const char *mww_name(void) { return s_name; }

// Ein Merkmalsvektor (10 ms) ins Modell. true = erkannt
static bool infer(const uint16_t *values)
{
    TfLiteTensor *in = s_interp->input(0);
    int stride = in->dims->data[1];
    int8_t *dst = tflite::GetTensorData<int8_t>(in) + FEATURES * s_stride_step;
    for (int i = 0; i < FEATURES; i++) {
        // wie ESPHome: (Wert / 25.6 / 26.0) * 256 - 128, in Ganzzahlen
        int32_t v = ((int32_t)values[i] * 256 + 333) / 666 - 128;
        dst[i] = (int8_t)(v < -128 ? -128 : v > 127 ? 127 : v);
    }
    bool fresh = false;
    if (++s_stride_step >= stride) {
        s_stride_step = 0;
        if (s_interp->Invoke() != kTfLiteOk) return false;
        s_prob_idx = (s_prob_idx + 1) % s_window;
        s_probs[s_prob_idx] = s_interp->output(0)->data.uint8[0];
        fresh = true;
    }
    // Abkuehlen: erst zaehlen, wenn die Wahrscheinlichkeit wieder unter der Schwelle war
    if (s_probs[s_prob_idx] < s_cutoff && s_ignore < 0) s_ignore++;
    if (!fresh || s_ignore < 0) return false;
    uint32_t sum = 0;
    for (int i = 0; i < s_window; i++) sum += s_probs[i];
    if (sum > (uint32_t)s_cutoff * s_window) {
        ESP_LOGI(TAG, "erkannt (Mittel %.2f)", sum / (255.0f * s_window));
        mww_reset();
        return true;
    }
    return false;
}

extern "C" bool mww_feed(const int16_t *samples, size_t n)
{
    if (!s_ready) return false;
    bool hit = false;
    while (n > 0) {
        size_t read = 0;
        FrontendOutput o = FrontendProcessSamples(&s_fstate, samples, n, &read);
        if (read == 0) break;
        samples += read;
        n -= read;
        if (o.size == FEATURES && infer(o.values)) hit = true;
    }
    return hit;
}
