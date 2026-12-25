// Schnittstellen der KI-Anbieter, siehe api.h
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "api.h"

#ifdef HOST_TEST
#define EXT_RAM_BSS_ATTR
#define ESP_LOGI(t, ...) ((void)t)
#define ESP_LOGW(t, ...) ((void)t, fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#define ESP_LOGE ESP_LOGW
#define psram_calloc(n) calloc(1, n)
#define lock()
#define unlock()
extern const char *host_version;
extern const char *host_builtin;
#define FIRMWARE host_version
#define BUILTIN host_builtin
int version_cmp(const char *a, const char *b);
#else
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "repo.h"
#define psram_calloc(n) heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM)
static SemaphoreHandle_t s_mx;
static void lock(void) { xSemaphoreTake(s_mx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mx); }
extern const char s_builtin[] asm("_binary_anbieter_json_start");
#define FIRMWARE esp_app_get_description()->version
#define BUILTIN s_builtin
#endif

static const char *TAG = "anbieter";

#define FORMAT    1
#define PATH_LEN  160
#define PATCH_LEN 1024
#define PAIRS     12
#define NAME_LEN  64
#define MODEL_TAG "{modell}"
#define AUDIO_TAG "{ton}"

// Links steht der Name, den die Firmware kennt, rechts der heutige des Anbieters
typedef struct { int n; char known[PAIRS][NAME_LEN], now[PAIRS][NAME_LEN]; } pairs_t;
typedef struct {
    char path[PATH_LEN];
    char head[API_HEAD_LEN], tail[API_TAIL_LEN];
    char patch[PATCH_LEN];      // JSON Merge Patch (RFC 7396) als Text, leer = keiner
    pairs_t rename;             // Felder der Anfrage, als Pfad: "session.audio.output.voice"
    pairs_t events;             // Ereignisnamen ("type"), in beide Richtungen
    pairs_t fields;             // Felder der Antwort
} iface_t;
typedef struct { char date[16]; iface_t i[API_N]; } file_t;

static const struct { const char *name, *host; bool audio; } IFACE[API_N] = {
    { "openai_sprache",    "wss://api.openai.com", true },
    { "openai_suche",      "https://api.openai.com", false },
    { "gemini_sprache",    "wss://generativelanguage.googleapis.com", true },
    { "mistral_text",      "https://api.mistral.ai", false },
    { "mistral_abschrift", "https://api.mistral.ai", false },
    { "mistral_stimme",    "https://api.mistral.ai", false },
    { "mistral_suche",     "https://api.mistral.ai", false },
};

static EXT_RAM_BSS_ATTR file_t s_file;

// ---- Pruefen ---------------------------------------------------------------------
static const char LETTERS[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static bool only(const char *s, const char *extra)
{
    for (; *s; s++) if (!strchr(LETTERS, *s) && !strchr(extra, *s)) return false;
    return true;
}

// "/v1/realtime?model={modell}": beginnt mit genau einem "/", damit der Server fest bleibt
static bool path_ok(const char *p)
{
    char rest[PATH_LEN];
    size_t n = strlen(p);
    if (n < 2 || n >= PATH_LEN || p[0] != '/' || p[1] == '/' || strstr(p, "..")) return false;
    const char *tag = strstr(p, MODEL_TAG);
    if (!tag) return only(p, "/._?=&-:");
    snprintf(rest, sizeof(rest), "%.*s%s", (int)(tag - p), p, tag + strlen(MODEL_TAG));
    return only(rest, "/._?=&-:");
}

// Anweisungen und Werkzeuge bleiben im Code (Kindersicherung), und in einer Anfrage hat keine
// Adresse etwas verloren
static bool patch_ok(const cJSON *p)
{
    static const char *const FIXED[] = { "instructions", "systemInstruction", "system_instruction", "messages", "tools", "tool_choice" };
    const cJSON *c;
    if (cJSON_IsString(p) && strstr(p->valuestring, "://")) return false;
    cJSON_ArrayForEach(c, p) {
        for (size_t i = 0; c->string && i < sizeof(FIXED) / sizeof(FIXED[0]); i++) if (!strcmp(c->string, FIXED[i])) return false;
        if (!patch_ok(c)) return false;
    }
    return true;
}

static bool read_pairs(const cJSON *o, pairs_t *out)
{
    const cJSON *c;
    out->n = 0;
    if (!cJSON_IsObject(o)) return false;
    cJSON_ArrayForEach(c, o) {
        if (out->n == PAIRS || !cJSON_IsString(c)) return false;
        const char *a = c->string, *b = c->valuestring;
        if (!a[0] || !b[0] || strlen(a) >= NAME_LEN || strlen(b) >= NAME_LEN || !only(a, "._-") || !only(b, "._-")) return false;
        strcpy(out->known[out->n], a);
        strcpy(out->now[out->n++], b);
    }
    return true;
}

// {"type":"...","audio":"{ton}"} am Platzhalter teilen
static bool read_audio(const cJSON *o, iface_t *out)
{
    if (!cJSON_IsObject(o)) return false;
    char *t = cJSON_PrintUnformatted(o);
    char *tag = t ? strstr(t, "\"" AUDIO_TAG "\"") : NULL;
    bool ok = false;
    if (tag) {
        size_t h = tag + 1 - t;
        const char *tail = tag + 1 + strlen(AUDIO_TAG);
        ok = h < API_HEAD_LEN && strlen(tail) < API_TAIL_LEN && !strstr(tail, AUDIO_TAG) && patch_ok(o);
        if (ok) {
            memcpy(out->head, t, h);
            out->head[h] = 0;
            strcpy(out->tail, tail);
        }
    }
    free(t);
    return ok;
}

// Ein Eintrag; ein einziges falsches Feld macht ihn ungueltig. Pfad und Tonstueck duerfen fehlen,
// dann gelten die eingebauten.
static const char *read_entry(const cJSON *e, int a, iface_t *out)
{
    const cJSON *c;
    out->patch[0] = 0;
    out->rename.n = out->events.n = out->fields.n = 0;
    cJSON_ArrayForEach(c, e) {
        const char *k = c->string;
        bool ok = false;
        if (!strcmp(k, "ab_firmware") || !strcmp(k, "hinweis")) ok = cJSON_IsString(c);
        else if (!strcmp(k, "pfad")) {
            ok = cJSON_IsString(c) && path_ok(c->valuestring);
            if (ok) strcpy(out->path, c->valuestring);
        } else if (!strcmp(k, "ton")) ok = IFACE[a].audio && read_audio(c, out);
        else if (!strcmp(k, "umbenennen")) ok = read_pairs(c, &out->rename);
        else if (!strcmp(k, "ereignisse")) ok = read_pairs(c, &out->events);
        else if (!strcmp(k, "antwort")) ok = read_pairs(c, &out->fields);
        else if (!strcmp(k, "aendern")) {
            ok = cJSON_IsObject(c) && patch_ok(c) && cJSON_PrintPreallocated((cJSON *)c, out->patch, PATCH_LEN, false);
        }
        if (!ok) return k;
    }
    return NULL;
}

// Je Schnittstelle gilt der erste Eintrag, den diese Firmware kann. false = Datei unbrauchbar
static bool parse(const char *txt, file_t *out, const char *from)
{
    cJSON *j = cJSON_Parse(txt);
    const cJSON *fmt = cJSON_GetObjectItemCaseSensitive(j, "format");
    const cJSON *date = cJSON_GetObjectItemCaseSensitive(j, "stand");
    const cJSON *all = cJSON_GetObjectItemCaseSensitive(j, "schnittstellen");
    bool ok = cJSON_IsNumber(fmt) && fmt->valueint == FORMAT && cJSON_IsObject(all) &&
              cJSON_IsString(date) && strlen(date->valuestring) == 10;
    if (!ok) ESP_LOGW(TAG, "Datei (%s) unbrauchbar", from);
    else strcpy(out->date, date->valuestring);
    for (int a = 0; ok && a < API_N; a++) {
        const cJSON *list = cJSON_GetObjectItemCaseSensitive(all, IFACE[a].name), *e;
        if (list && !cJSON_IsArray(list)) { ESP_LOGW(TAG, "%s (%s): keine Liste", IFACE[a].name, from); ok = false; }
        cJSON_ArrayForEach(e, list) {
            const cJSON *min = cJSON_GetObjectItemCaseSensitive(e, "ab_firmware");
            if (cJSON_IsString(min) && version_cmp(FIRMWARE, min->valuestring) < 0) continue;
            const char *bad = cJSON_IsObject(e) ? read_entry(e, a, &out->i[a]) : "Eintrag";
            if (bad) { ESP_LOGW(TAG, "%s (%s): %s ist ungueltig", IFACE[a].name, from, bad); ok = false; }
            break;
        }
    }
    cJSON_Delete(j);
    return ok;
}

bool api_use(const char *txt, const char *from)
{
    file_t *f = psram_calloc(sizeof(file_t));
    if (!f) return false;
    char base[16];
    bool ok = parse(BUILTIN, f, "eingebaut");
    if (ok && txt != BUILTIN) {
        strcpy(base, f->date);
        ok = parse(txt, f, from);
        if (ok && strcmp(f->date, base) < 0) {      // nach einem Firmware-Update waere das ein Rueckschritt
            ESP_LOGI(TAG, "Datei (%s) vom %s ist aelter als die eingebaute", from, f->date);
            memset(f, 0, sizeof(*f));
            ok = parse(BUILTIN, f, "eingebaut");
        }
    }
    if (ok) {
        lock();
        memcpy(&s_file, f, sizeof(s_file));
        unlock();
        ESP_LOGI(TAG, "Anbieter-Datei vom %s (%s)", f->date, from);
    }
    free(f);
    return ok;
}

void api_init(void)
{
#ifndef HOST_TEST
    s_mx = xSemaphoreCreateMutex();
#endif
    api_use(BUILTIN, "eingebaut");
}

// ---- Anwenden --------------------------------------------------------------------
void api_url(api_t a, const char *model, char *out, size_t len)
{
    lock();
    const char *p = s_file.i[a].path, *tag = strstr(p, MODEL_TAG);
    if (tag) snprintf(out, len, "%s%.*s%s%s", IFACE[a].host, (int)(tag - p), p, model, tag + strlen(MODEL_TAG));
    else snprintf(out, len, "%s%s", IFACE[a].host, p);
    unlock();
}

void api_audio(api_t a, char head[API_HEAD_LEN], char tail[API_TAIL_LEN])
{
    lock();
    strcpy(head, s_file.i[a].head);
    strcpy(tail, s_file.i[a].tail);
    unlock();
}

// Element zu "a.b.c"; mit 'make' fehlende Objekte anlegen. Liefert das Elternobjekt, *leaf den letzten Namen.
static cJSON *walk(cJSON *o, char *path, bool make, char **leaf)
{
    char *dot;
    while ((dot = strchr(path, '.'))) {
        *dot = 0;
        cJSON *c = cJSON_GetObjectItemCaseSensitive(o, path);
        if (!c && make) c = cJSON_AddObjectToObject(o, path);
        if (!cJSON_IsObject(c)) return NULL;
        o = c;
        path = dot + 1;
    }
    *leaf = path;
    return o;
}

static void move(cJSON *msg, const char *from, const char *to)
{
    char f[NAME_LEN], t[NAME_LEN], *lf, *lt;
    strcpy(f, from);
    strcpy(t, to);
    cJSON *src = walk(msg, f, false, &lf);
    if (!src || !cJSON_GetObjectItemCaseSensitive(src, lf)) return;
    cJSON *dst = walk(msg, t, true, &lt);
    if (!dst) return;
    cJSON *v = cJSON_DetachItemFromObjectCaseSensitive(src, lf);
    cJSON_DeleteItemFromObjectCaseSensitive(dst, lt);
    cJSON_AddItemToObject(dst, lt, v);
}

// JSON Merge Patch: null loescht, Objekte werden vereint, alles andere ersetzt
static void merge(cJSON *dst, const cJSON *patch)
{
    const cJSON *c;
    cJSON_ArrayForEach(c, patch) {
        cJSON *have = cJSON_GetObjectItemCaseSensitive(dst, c->string);
        if (cJSON_IsNull(c)) { cJSON_DeleteItemFromObjectCaseSensitive(dst, c->string); continue; }
        if (cJSON_IsObject(c)) {
            if (!cJSON_IsObject(have)) {
                cJSON_DeleteItemFromObjectCaseSensitive(dst, c->string);
                have = cJSON_AddObjectToObject(dst, c->string);
            }
            merge(have, c);
            continue;
        }
        cJSON_DeleteItemFromObjectCaseSensitive(dst, c->string);
        cJSON_AddItemToObject(dst, c->string, cJSON_Duplicate(c, true));
    }
}

static void set_event(cJSON *msg, const pairs_t *p, bool out)
{
    cJSON *t = cJSON_GetObjectItemCaseSensitive(msg, "type");
    if (!cJSON_IsString(t)) return;
    for (int i = 0; i < p->n; i++) {
        if (strcmp(t->valuestring, out ? p->known[i] : p->now[i])) continue;
        cJSON_SetValuestring(t, out ? p->now[i] : p->known[i]);
        return;
    }
}

void api_event_out(api_t a, cJSON *msg)
{
    lock();
    set_event(msg, &s_file.i[a].events, true);
    unlock();
}

void api_out(api_t a, cJSON *msg)
{
    lock();
    const iface_t *f = &s_file.i[a];
    set_event(msg, &f->events, true);
    for (int i = 0; i < f->rename.n; i++) move(msg, f->rename.known[i], f->rename.now[i]);
    cJSON *patch = f->patch[0] ? cJSON_Parse(f->patch) : NULL;
    unlock();
    merge(msg, patch);
    cJSON_Delete(patch);
}

static void rename_fields(cJSON *o, const pairs_t *p)
{
    cJSON *c;
    cJSON_ArrayForEach(c, o) {
        for (int i = 0; c->string && i < p->n; i++) {
            if (strcmp(c->string, p->now[i])) continue;
            char *s = cJSON_malloc(strlen(p->known[i]) + 1);
            if (!s) break;
            strcpy(s, p->known[i]);
            if (!(c->type & cJSON_StringIsConst)) cJSON_free(c->string);
            c->type &= ~cJSON_StringIsConst;
            c->string = s;
            break;
        }
        // Angaben fuer ein Werkzeug gehoeren uns, nicht dem Anbieter
        if (c->string && (!strcmp(c->string, "args") || !strcmp(c->string, "arguments"))) continue;
        rename_fields(c, p);
    }
}

void api_in(api_t a, cJSON *msg)
{
    if (!msg) return;
    lock();
    const iface_t *f = &s_file.i[a];
    if (f->fields.n) rename_fields(msg, &f->fields);
    if (f->events.n) set_event(msg, &f->events, false);
    unlock();
}
