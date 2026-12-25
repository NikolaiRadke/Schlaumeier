// Wake Word mit einem microWakeWord-Modell (TFLite Micro).
//
// Eigenstaendig auf Grundlage der Schnittstellen von TFLite Micro und des
// Micro-Frontends geschrieben (beide Apache-2.0). Ablauf:
//   Ton (16 kHz) -> alle 10 ms ein Spektrum mit 40 Baendern -> Modell -> Wahrscheinlichkeit
// Das Modell merkt sich die Vergangenheit selbst und bekommt nur neue Spektren.
#include "mww.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "frontend_util.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

static const char *TAG = "mww";

// Eingebautes Modell "Schlaumeier" (main/wakeword/, siehe CMakeLists.txt)
extern const uint8_t builtin_model[] asm("_binary_schlaumeier_tflite_start");
extern const uint8_t builtin_model_end[] asm("_binary_schlaumeier_tflite_end");
extern const char builtin_json[] asm("_binary_schlaumeier_json_start");

namespace {

constexpr int kRate = 16000;
constexpr int kBands = 40;
// Das Frontend liefert ganze Zahlen, trainiert wird mit diesem Vielfachen davon
constexpr float kFeatureScale = 0.0390625f;
constexpr int kMaxWindow = 32;
constexpr int kWarmupMs = 1000;      // so lange ist der Verlauf im Modell nach dem Start noch leer
constexpr size_t kMaxModel = 512 * 1024;
constexpr size_t kMaxArena = 256 * 1024;
constexpr int kMaxVariables = 24;    // Zustaende, die sich ein Streaming-Modell merkt
constexpr size_t kVariableArena = 2048;
constexpr int kStepMs = 10;

using Ops = tflite::MicroMutableOpResolver<13>;

struct Settings {
    char name[32] = "";
    float cutoff = 0;
    int window = 0;
    size_t arena = 0;
};

Settings s_set;
Ops s_ops;
bool s_ops_ready = false;
FrontendState s_frontend;
tflite::MicroInterpreter *s_net = nullptr;
tflite::MicroResourceVariables *s_vars = nullptr;
TfLiteTensor *s_in = nullptr, *s_out = nullptr;
uint8_t *s_arena = nullptr, *s_var_arena = nullptr;
int s_frames_per_run = 0;            // Spektren je Aufruf des Modells
int s_frames = 0;                    // davon schon im Eingang
int s_warmup = 0;                    // Aufrufe, die noch nicht zaehlen
int s_history[kMaxWindow];           // letzte Ergebnisse, 0..255
int s_pos = 0, s_sum = 0;
int s_sum_needed = 0;                // Summe ueber das Fenster, ab der es zaehlt

uint8_t *big_alloc(size_t n)
{
    return (uint8_t *)heap_caps_aligned_alloc(16, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

// Ganze Datei in den PSRAM, dahinter eine Null. nullptr bei Fehlern.
uint8_t *read_file(const char *path, size_t max, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return nullptr;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *buf = nullptr;
    if (n > 0 && (size_t)n <= max) buf = big_alloc(n + 1);
    if (buf && fread(buf, 1, n, f) != (size_t)n) {
        heap_caps_free(buf);
        buf = nullptr;
    }
    fclose(f);
    if (buf) {
        buf[n] = 0;
        *size = n;
    }
    return buf;
}

// Beschreibung zum Modell: Name, Schwelle, Fenster und Speicherbedarf
bool parse_settings(const char *json, Settings *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    const cJSON *micro = cJSON_GetObjectItem(root, "micro");
    const cJSON *name = cJSON_GetObjectItem(root, "wake_word");
    const cJSON *cutoff = cJSON_GetObjectItem(micro, "probability_cutoff");
    const cJSON *window = cJSON_GetObjectItem(micro, "sliding_window_size");
    const cJSON *step = cJSON_GetObjectItem(micro, "feature_step_size");
    const cJSON *arena = cJSON_GetObjectItem(micro, "tensor_arena_size");
    snprintf(out->name, sizeof(out->name), "%s", cJSON_IsString(name) ? name->valuestring : "Wake Word");
    out->cutoff = cJSON_IsNumber(cutoff) ? (float)cutoff->valuedouble : 0.95f;
    out->window = cJSON_IsNumber(window) ? window->valueint : 5;
    out->arena = cJSON_IsNumber(arena) && arena->valueint > 0 ? arena->valueint : 32 * 1024;
    bool ok = out->cutoff > 0 && out->cutoff < 1 && out->window >= 1 && out->window <= kMaxWindow &&
              (!step || step->valueint == kStepMs);
    cJSON_Delete(root);
    return ok;
}

// Genau die Rechenschritte, aus denen die Modelle bestehen
bool register_ops()
{
    if (s_ops_ready) return true;
    s_ops_ready = s_ops.AddVarHandle() == kTfLiteOk && s_ops.AddCallOnce() == kTfLiteOk &&
                  s_ops.AddReadVariable() == kTfLiteOk && s_ops.AddAssignVariable() == kTfLiteOk &&
                  s_ops.AddConv2D() == kTfLiteOk && s_ops.AddDepthwiseConv2D() == kTfLiteOk &&
                  s_ops.AddFullyConnected() == kTfLiteOk && s_ops.AddLogistic() == kTfLiteOk &&
                  s_ops.AddQuantize() == kTfLiteOk && s_ops.AddReshape() == kTfLiteOk &&
                  s_ops.AddStridedSlice() == kTfLiteOk && s_ops.AddConcatenation() == kTfLiteOk &&
                  s_ops.AddSplitV() == kTfLiteOk;
    return s_ops_ready;
}

// Muss zu den Merkmalen passen, mit denen microWakeWord trainiert
bool start_frontend()
{
    FrontendConfig c;
    FrontendFillConfigWithDefaults(&c);
    c.window.size_ms = 30;
    c.window.step_size_ms = kStepMs;
    c.filterbank.num_channels = kBands;
    c.filterbank.lower_band_limit = 125.0f;
    c.filterbank.upper_band_limit = 7500.0f;
    c.noise_reduction.smoothing_bits = 10;
    c.noise_reduction.even_smoothing = 0.025f;
    c.noise_reduction.odd_smoothing = 0.06f;
    c.noise_reduction.min_signal_remaining = 0.05f;
    c.pcan_gain_control.enable_pcan = 1;
    c.pcan_gain_control.strength = 0.95f;
    c.pcan_gain_control.offset = 80.0f;
    c.pcan_gain_control.gain_bits = 21;
    c.log_scale.enable_log = 1;
    c.log_scale.scale_shift = 6;
    return FrontendPopulateState(&c, &s_frontend, kRate);
}

// Eingang [1, Spektren, 40] als int8, Ausgang eine Wahrscheinlichkeit als uint8
bool tensors_fit()
{
    s_in = s_net->input(0);
    s_out = s_net->output(0);
    return s_in && s_out && s_in->type == kTfLiteInt8 && s_in->dims->size == 3 && s_in->dims->data[1] > 0 &&
           s_in->dims->data[2] == kBands && s_in->params.scale > 0 && s_out->type == kTfLiteUInt8 &&
           s_out->bytes == 1;
}

void stop_net()
{
    delete s_net;
    s_net = nullptr;
    s_vars = nullptr;
    s_in = s_out = nullptr;
    heap_caps_free(s_arena);
    heap_caps_free(s_var_arena);
    s_arena = s_var_arena = nullptr;
}

// Modell aufbauen. Reicht der Speicher aus der Beschreibung nicht, mit mehr noch einmal.
bool start_net(const tflite::Model *model)
{
    for (size_t size = std::max<size_t>(s_set.arena, 16 * 1024); size <= kMaxArena; size += size / 2) {
        s_arena = big_alloc(size);
        s_var_arena = big_alloc(kVariableArena);
        if (!s_arena || !s_var_arena) break;
        tflite::MicroAllocator *va = tflite::MicroAllocator::Create(s_var_arena, kVariableArena);
        s_vars = va ? tflite::MicroResourceVariables::Create(va, kMaxVariables) : nullptr;
        if (!s_vars) break;
        s_net = new tflite::MicroInterpreter(model, s_ops, s_arena, size, s_vars);
        if (s_net->AllocateTensors() == kTfLiteOk) {
            ESP_LOGI(TAG, "Modell braucht %u von %u Bytes", (unsigned)s_net->arena_used_bytes(), (unsigned)size);
            if (tensors_fit()) return true;
            break;
        }
        stop_net();
    }
    stop_net();
    return false;
}

bool start(const uint8_t *data, size_t size, const char *json)
{
    if (!parse_settings(json, &s_set)) {
        ESP_LOGE(TAG, "Beschreibung (.json) passt nicht");
        return false;
    }
    flatbuffers::Verifier check(data, size);
    if (!tflite::VerifyModelBuffer(check)) {
        ESP_LOGE(TAG, "Kein TFLite-Modell");
        return false;
    }
    const tflite::Model *model = tflite::GetModel(data);
    if (model->version() != TFLITE_SCHEMA_VERSION || !register_ops() || !start_net(model)) {
        ESP_LOGE(TAG, "Modell laesst sich nicht starten");
        return false;
    }
    if (!start_frontend()) {
        ESP_LOGE(TAG, "Kein Speicher fuer das Frontend");
        stop_net();
        return false;
    }
    s_frames_per_run = s_in->dims->data[1];
    s_sum_needed = (int)std::lround(s_set.cutoff * 255.0f * s_set.window);
    mww_reset();
    ESP_LOGI(TAG, "\"%s\", Schwelle %.2f", s_set.name, s_set.cutoff);
    return true;
}

void put_frame(const uint16_t *bands)
{
    const float factor = kFeatureScale / s_in->params.scale;
    int8_t *dst = s_in->data.int8 + s_frames * kBands;
    for (int i = 0; i < kBands; i++) {
        long v = std::lround(bands[i] * factor) + s_in->params.zero_point;
        dst[i] = (int8_t)std::clamp(v, -128L, 127L);
    }
    s_frames++;
}

// Ein Ergebnis aufnehmen. true, wenn der Mittelwert ueber das Fenster die Schwelle erreicht.
bool rate_result(int value)
{
    if (s_warmup > 0) {
        s_warmup--;
        return false;
    }
    s_sum += value - s_history[s_pos];
    s_history[s_pos] = value;
    s_pos = (s_pos + 1) % s_set.window;
    return s_sum > s_sum_needed;
}

}  // namespace

bool mww_load(const char *tflite_path, const char *json_path)
{
    size_t model_size = 0, json_size = 0;
    uint8_t *model = read_file(tflite_path, kMaxModel, &model_size);
    uint8_t *json = read_file(json_path, 8 * 1024, &json_size);
    bool ok = model && json && start(model, model_size, (const char *)json);
    heap_caps_free(json);
    if (!ok) heap_caps_free(model);   // sonst liest der Interpreter weiter daraus
    return ok;
}

bool mww_load_builtin(void)
{
    // Aus dem Flash in den PSRAM: schneller und richtig ausgerichtet
    size_t size = builtin_model_end - builtin_model;
    uint8_t *model = big_alloc(size);
    if (!model) return false;
    memcpy(model, builtin_model, size);
    bool ok = start(model, size, builtin_json);
    if (!ok) heap_caps_free(model);
    return ok;
}

bool mww_feed(const int16_t *samples, size_t n)
{
    if (!s_net) return false;
    bool hit = false;
    while (n > 0) {
        size_t used = 0;
        FrontendOutput out = FrontendProcessSamples(&s_frontend, samples, n, &used);
        samples += used;
        n -= used;
        if (out.size != kBands) continue;   // noch kein ganzes Fenster beisammen
        put_frame(out.values);
        if (s_frames < s_frames_per_run) continue;
        s_frames = 0;
        if (s_net->Invoke() != kTfLiteOk) {
            ESP_LOGE(TAG, "Modell bricht ab");
            return false;
        }
        if (rate_result(s_out->data.uint8[0])) hit = true;
    }
    if (hit) mww_reset();   // dasselbe Wort nicht zweimal melden
    return hit;
}

void mww_reset(void)
{
    if (!s_net) return;
    FrontendReset(&s_frontend);
    s_vars->ResetAll();
    s_frames = 0;
    std::fill(std::begin(s_history), std::end(s_history), 0);
    s_pos = s_sum = 0;
    s_warmup = kWarmupMs / (kStepMs * s_frames_per_run);
}

// Auf der Logit-Skala macht eine Stufe ueberall aehnlich viel aus.
// Beim eingebauten Wort (0,98) reicht das von 0,996 bis 0,90.
float mww_threshold(float base, int level)
{
    float logit = std::log(base / (1.0f - base)) - 0.425f * level;
    return 1.0f / (1.0f + std::exp(-logit));
}

void mww_set_sensitivity(int level)
{
    if (!s_net) return;
    float cutoff = mww_threshold(s_set.cutoff, level);
    // Das Modell liefert hoechstens 255, die Summe muss darueber liegen koennen
    s_sum_needed = std::min((int)std::lround(cutoff * 255.0f * s_set.window), 255 * s_set.window - 1);
    ESP_LOGI(TAG, "Empfindlichkeit %d, Schwelle %.3f", level, cutoff);
}

const char *mww_name(void) { return s_set.name; }
