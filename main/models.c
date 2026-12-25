// Modell-Liste: eingebaut (modelle.json), aus dem Zwischenspeicher im Flash oder frisch
// aus dem GitHub-Repo. Siehe models.h
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"
#include "config.h"
#include "lang.h"
#include "models.h"
#include "net.h"
#include "storage.h"

static const char *TAG = "modelle";

#define LIST_URL    "https://raw.githubusercontent.com/NikolaiRadke/Schlaumeier/main/modelle.json"
#define LIST_FORMAT 1
#define CACHE_FILE  "modelle.json"
#define BODY_MAX    (16 * 1024)
#define REFRESH_S   (24 * 3600)
#define RETRY_S     (30 * 60)       // nach einem Fehler
#define USER_AGENT  "Schlaumeier/1.0"

extern const char s_builtin[] asm("_binary_modelle_json_start");

typedef struct { char name[MODEL_NAME_LEN]; model_price_t price; } model_t;
typedef struct { char date[16]; model_t m[MODEL_N]; } list_t;

static const char *const ROLES[MODEL_N] = {
    "openai_sprache", "openai_abschrift", "openai_suche", "gemini_sprache",
    "mistral_text", "mistral_abschrift", "mistral_stimme",
};

static list_t s_list;
static SemaphoreHandle_t s_mx;
static volatile bool s_busy, s_abort;
static time_t s_next;
static char *s_save;                // geladene Liste, wartet aufs Schreiben in den Flash

static void lock(void) { xSemaphoreTake(s_mx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mx); }

// ---- Lesen und pruefen -----------------------------------------------------------
// Der Name landet in Adressen und Anfragen, darum nur harmlose Zeichen
static bool name_ok(const char *s)
{
    size_t n = strlen(s);
    return n > 0 && n < MODEL_NAME_LEN &&
           strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") == n;
}

// Ist die Firmware mindestens Version 'min' ("1.2")?
static bool firmware_ok(const char *min)
{
    const char *have = esp_app_get_description()->version;
    for (int i = 0; i < 4; i++) {
        char *eh, *em;
        long h = strtol(have, &eh, 10), m = strtol(min, &em, 10);
        if (h != m) return h > m;
        have = *eh == '.' ? eh + 1 : eh;
        min = *em == '.' ? em + 1 : em;
    }
    return true;
}

static void price(const cJSON *o, const char *key, float *out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (cJSON_IsNumber(v) && v->valuedouble >= 0 && v->valuedouble < 10000) *out = (float)v->valuedouble;
}

// Uebernimmt je Aufgabe den ersten Eintrag, den diese Firmware kann. Fehlt eine Aufgabe,
// bleibt stehen, was in 'out' schon steht. false = Liste unbrauchbar, 'out' unveraendert.
static bool parse_list(const char *txt, list_t *out)
{
    cJSON *j = cJSON_Parse(txt);
    const cJSON *fmt = cJSON_GetObjectItemCaseSensitive(j, "format");
    const cJSON *date = cJSON_GetObjectItemCaseSensitive(j, "stand");
    const cJSON *all = cJSON_GetObjectItemCaseSensitive(j, "modelle");
    bool ok = cJSON_IsNumber(fmt) && fmt->valueint == LIST_FORMAT && cJSON_IsObject(all) &&
              cJSON_IsString(date) && strlen(date->valuestring) == 10;
    if (ok) {
        memcpy(out->date, date->valuestring, 11);
        for (int r = 0; r < MODEL_N; r++) {
            const cJSON *e;
            cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(all, ROLES[r])) {
                const cJSON *name = cJSON_GetObjectItemCaseSensitive(e, "modell");
                const cJSON *min = cJSON_GetObjectItemCaseSensitive(e, "ab_firmware");
                if (!cJSON_IsString(name) || !name_ok(name->valuestring)) continue;
                if (min && (!cJSON_IsString(min) || !firmware_ok(min->valuestring))) continue;
                model_t *m = &out->m[r];
                strcpy(m->name, name->valuestring);
                // Nicht genannte Preise bleiben, wie sie waren
                price(e, "ton_rein", &m->price.audio_in);
                price(e, "ton_cache", &m->price.audio_cached);
                price(e, "ton_raus", &m->price.audio_out);
                price(e, "text_rein", &m->price.text_in);
                price(e, "text_cache", &m->price.text_cached);
                price(e, "text_raus", &m->price.text_out);
                price(e, "je_suche", &m->price.per_search);
                price(e, "je_minute", &m->price.per_minute);
                price(e, "je_mio_zeichen", &m->price.per_mchar);
                break;
            }
        }
    }
    cJSON_Delete(j);
    return ok;
}

// Liste auf die eingebaute aufsetzen. Aeltere als die eingebaute gelten nicht: nach einem
// Firmware-Update waere der Zwischenspeicher sonst ein Rueckschritt.
static bool use_list(const char *txt, const char *from)
{
    list_t base = { 0 }, l;
    if (!parse_list(s_builtin, &base)) return false;
    l = base;
    if (!parse_list(txt, &l)) { ESP_LOGW(TAG, "Liste (%s) unbrauchbar", from); return false; }
    if (strcmp(l.date, base.date) < 0) { ESP_LOGI(TAG, "Liste (%s) vom %s ist aelter als die eingebaute", from, l.date); l = base; }
    lock();
    for (int r = 0; r < MODEL_N; r++)
        if (s_list.m[r].name[0] && strcmp(s_list.m[r].name, l.m[r].name))
            ESP_LOGI(TAG, "%s: %s statt %s", ROLES[r], l.m[r].name, s_list.m[r].name);
    s_list = l;
    unlock();
    ESP_LOGI(TAG, "Modell-Liste vom %s (%s)", l.date, from);
    return true;
}

void models_init(void)
{
    s_mx = xSemaphoreCreateMutex();
    use_list(s_builtin, "eingebaut");
    char *txt = storage_read(CACHE_FILE, NULL);
    if (txt) use_list(txt, "gespeichert");
    free(txt);
}

// ---- Laden -----------------------------------------------------------------------
static char *download(void)
{
    esp_http_client_config_t c = {
        .url = LIST_URL,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        .buffer_size = 2048,
        .user_agent = USER_AGENT,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    char *buf = NULL;
    if (esp_http_client_open(h, 0) != ESP_OK) {
        ESP_LOGW(TAG, "keine Verbindung");
    } else {
        esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h), got = 0, r = 0;
        if (status != 200) ESP_LOGW(TAG, "HTTP %d", status);
        else buf = heap_caps_malloc(BODY_MAX, MALLOC_CAP_SPIRAM);
        while (buf && !s_abort && got < BODY_MAX - 1 && (r = esp_http_client_read(h, buf + got, BODY_MAX - 1 - got)) > 0) got += r;
        if (buf) buf[got] = 0;
        if (buf && (s_abort || r < 0 || !esp_http_client_is_complete_data_received(h))) { free(buf); buf = NULL; }
    }
    esp_http_client_cleanup(h);
    return buf;
}

static void fetch_task(void *arg)
{
    char *txt = download();
    bool ok = txt && !s_abort && use_list(txt, "GitHub");
    if (ok) {
        lock();
        free(s_save);
        s_save = txt;       // schreibt models_tick: Flash-Schreiben geht nicht aus einer Task mit PSRAM-Stack
        unlock();
    } else free(txt);
    s_next = time(NULL) + (s_abort ? 60 : ok ? REFRESH_S : RETRY_S);
    s_busy = false;
    vTaskDeleteWithCaps(NULL);
}

void models_tick(time_t now, bool session)
{
    if (session || s_busy) return;
    if (s_save) {
        lock();
        char *txt = s_save;
        s_save = NULL;
        unlock();
        // Nur schreiben, wenn sich etwas geaendert hat: schont den Flash
        char *old = storage_read(CACHE_FILE, NULL);
        if (!old || strcmp(old, txt)) storage_write_safe(CACHE_FILE, txt);
        free(old);
        free(txt);
        return;
    }
    if (now < s_next || !net_wifi_connected() || !net_time_valid()) return;
    static time_t last_start;
    if (now - last_start < 60) return;
    last_start = now;
    s_busy = true;
    s_abort = false;
    if (xTaskCreatePinnedToCoreWithCaps(fetch_task, "modelle", 8192, NULL, 2, NULL, tskNO_AFFINITY,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_busy = false;
        ESP_LOGW(TAG, "Task nicht gestartet");
    }
}

bool models_busy(void) { return s_busy; }

void models_pause(void)
{
    if (!s_busy) return;
    s_abort = true;
    for (int i = 0; i < 40 && s_busy; i++) vTaskDelay(pdMS_TO_TICKS(50));
}

void models_refresh(void) { s_next = 0; }

// ---- Abfragen --------------------------------------------------------------------
static const char *user_choice(model_role_t role)
{
    switch (role) {
        case MODEL_OPENAI_VOICE: return g_cfg.modell;
        case MODEL_OPENAI_SEARCH: return g_cfg.suchmodell;
        case MODEL_GEMINI_VOICE: return g_cfg.gemini_modell;
        case MODEL_MISTRAL_CHAT: return g_cfg.mistral_modell;
        default: return "";
    }
}

void model_name_auto(model_role_t role, char out[MODEL_NAME_LEN])
{
    lock();
    memcpy(out, s_list.m[role].name, MODEL_NAME_LEN);
    unlock();
}

void model_name(model_role_t role, char out[MODEL_NAME_LEN])
{
    const char *u = user_choice(role);
    if (u[0]) strlcpy(out, u, MODEL_NAME_LEN);
    else model_name_auto(role, out);
}

model_price_t model_price(model_role_t role)
{
    // Das grosse Realtime-Modell gibt es nur als eigene Einstellung (Stand Dezember 2026)
    static const model_price_t REALTIME_FULL = { 32.0f, 0.40f, 64.0f, 4.00f, 0.40f, 24.0f, 0, 0, 0 };
    if (role == MODEL_OPENAI_VOICE && g_cfg.modell[0] && !strstr(g_cfg.modell, "mini")) return REALTIME_FULL;
    lock();
    model_price_t p = s_list.m[role].price;
    unlock();
    return p;
}

bool model_is_old_default(const char *name)
{
    static const char *const OLD[] = { "gpt-realtime-2.1-mini", "gpt-6-luna", "gemini-live-1", "mistral-small-latest" };
    for (size_t i = 0; i < sizeof(OLD) / sizeof(OLD[0]); i++) if (!strcmp(name, OLD[i])) return true;
    return false;
}

bool model_error(int status, const char *text)
{
    if (status == 404) return true;
    if (!text || !strcasestr(text, "model")) return false;
    return strcasestr(text, "invalid_model") || strcasestr(text, "invalid model") || strcasestr(text, "model_not_found") ||
           strcasestr(text, "not found") || strcasestr(text, "does not exist") || strcasestr(text, "deprecated") ||
           strcasestr(text, "no longer");
}

void model_gone(char *out, size_t len)
{
    static const model_role_t CHOICE[] = { MODEL_OPENAI_VOICE, MODEL_GEMINI_VOICE, MODEL_MISTRAL_CHAT };   // wie provider_t
    const char *pn = config_provider_name();
    models_refresh();
    if (user_choice(CHOICE[config_provider()])[0])      // selbst eingetragen: da hilft die Liste nicht
        snprintf(out, len, T("%s kennt das Modell nicht. Bitte in der Konfiguration prüfen.", "%s doesn’t know the model. Please check the settings.", "%s no conoce el modelo. Revisa la configuración.", "%s ne connaît pas le modèle. Vérifie la configuration.", "%s non conosce il modello. Controlla le impostazioni."), pn);
    else
        snprintf(out, len, T("%s kennt das Modell nicht mehr. Ich lade die Modell-Liste neu, frag gleich noch einmal.",
                             "%s no longer knows the model. I’m reloading the model list, ask again in a moment.",
                             "%s ya no conoce el modelo. Vuelvo a cargar la lista, pregunta otra vez enseguida.",
                             "%s ne connaît plus le modèle. Je recharge la liste, redemande dans un instant.",
                             "%s non conosce più il modello. Ricarico la lista, richiedi tra un attimo."), pn);
}
