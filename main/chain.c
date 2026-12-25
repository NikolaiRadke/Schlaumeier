// Mistral als Kette (ANBIETER=mistral): Mistral hat keine Sprach-Schnittstelle
// fuer kleine Geraete. Darum hier Schritt fuer Schritt:
//   Mikrofon -> eigene Spracherkennung des Endes (Pegel) -> WAV
//   -> Voxtral Transcribe (Text) -> Mistral Chat mit Werkzeugen (Antworttext)
//   -> Voxtral TTS (gestreamt, WAV) -> Lautsprecher
// Die Zustaende und Rueckfragen verhalten sich wie bei der Realtime-Sitzung.
#include "esp_attr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/stream_buffer.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "mbedtls/base64.h"
#include "cJSON.h"
#include "config.h"
#include "audio.h"
#include "wake.h"
#include "usage.h"
#include "memory.h"
#include "tools.h"
#include "shortcut.h"
#include "mp3.h"
#include "ui.h"
#include "realtime.h"
#include "chain.h"
#include "lang.h"
#include "models.h"
#include "api.h"

static const char *TAG = "mistral";

#define FOLLOWUP_MS      8000
#define FIRST_SPEECH_MS  9000
#define MAX_UTTER_S      12
#define FRAME            320              // 20 ms bei 16 kHz
#define PREROLL_FRAMES   15               // 300 ms vor dem Sprechbeginn mitnehmen
#define END_SILENCE      40               // 800 ms Stille = Frage zu Ende
#define START_FRAMES     4                // 80 ms Sprache = Beginn
#define UP_BUF_BYTES     (16000 * 2 * 4)
#define REC_MAX          (16000 * MAX_UTTER_S)

static rt_state_cb_t s_cb;
static StreamBufferHandle_t s_up;
static volatile bool s_active, s_stop, s_user_end, s_listening;
static bool s_widget;
static rt_state_t s_state = RT_ENDED;
static EXT_RAM_BSS_ATTR char s_last_answer[1500];
static int16_t *s_rec;                    // Aufnahme (PSRAM)
static int s_rec_n;

static void set_state(rt_state_t s, const char *info)
{
    s_state = s;
    if (s_cb) s_cb(s, info);
}

static void fail(const char *why)
{
    ESP_LOGE(TAG, "%s", why);
    set_state(RT_FAILED, why);
    s_stop = true;
}

// ---- HTTP ---------------------------------------------------------------------
typedef bool (*body_sink_t)(const char *data, int len, void *ctx);   // false = abbrechen

static esp_http_client_handle_t open_post(const char *url, const char *ctype, int len)
{
    char auth[160];
    snprintf(auth, sizeof(auth), "Bearer %s", g_cfg.mistral_key);
    esp_http_client_config_t c = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 30000,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    esp_http_client_set_header(h, "Authorization", auth);
    esp_http_client_set_header(h, "Content-Type", ctype);
    if (esp_http_client_open(h, len) != ESP_OK) {
        ESP_LOGW(TAG, "Verbindung zu %s fehlgeschlagen", url);
        esp_http_client_cleanup(h);
        return NULL;
    }
    return h;
}

// Antwort lesen: in einen Puffer (sink == NULL) oder stueckweise an sink
static char *finish(esp_http_client_handle_t h, int *status, body_sink_t sink, void *ctx)
{
    esp_http_client_fetch_headers(h);
    *status = esp_http_client_get_status_code(h);
    const int cap = 96 * 1024;
    char *buf = heap_caps_malloc(sink && *status == 200 ? 4096 : cap, MALLOC_CAP_SPIRAM);
    int got = 0, r;
    if (buf) {
        if (sink && *status == 200) {
            while (!s_stop && (r = esp_http_client_read(h, buf, 4096)) > 0)
                if (!sink(buf, r, ctx)) break;
            free(buf);
            buf = NULL;
        } else {
            while ((r = esp_http_client_read(h, buf + got, cap - 1 - got)) > 0 && got < cap - 1) got += r;
            buf[got] = 0;
        }
    }
    esp_http_client_close(h);
    esp_http_client_cleanup(h);
    return buf;
}

static bool http_error(int status, const char *body)
{
    if (status == 200) return false;
    static char why[160];
    if (status == 401 || status == 403) snprintf(why, sizeof(why), "%s", T("Mistral lehnt den API-Key ab. Bitte in der Konfiguration prüfen.", "Mistral rejects the API key. Please check the settings.", "Mistral rechaza la clave API. Revisa la configuración.", "Mistral refuse la clé API. Vérifie la configuration.", "Mistral rifiuta la chiave API. Controlla le impostazioni."));
    else if (status == 429) snprintf(why, sizeof(why), "%s", T("Mistral meldet: Limit oder Guthaben erschöpft.", "Mistral says: limit or credit used up.", "Mistral dice: límite o saldo agotado.", "Mistral signale : limite ou crédit épuisé.", "Mistral segnala: limite o credito esaurito."));
    else if (status <= 0) snprintf(why, sizeof(why), "%s", T("Keine Verbindung zu Mistral.", "No connection to Mistral.", "Sin conexión con Mistral.", "Pas de connexion à Mistral.", "Nessuna connessione a Mistral."));
    else if (model_error(status, body)) model_gone(why, sizeof(why));
    else {
        snprintf(why, sizeof(why), T("Mistral meldet Fehler %d.", "Mistral reports error %d.", "Mistral informa del error %d.", "Mistral signale l’erreur %d.", "Mistral segnala l’errore %d."), status);
        models_refresh();     // vielleicht umgestellt, siehe Anbieter-Datei
    }
    if (body) ESP_LOGE(TAG, "HTTP %d: %.300s", status, body);
    fail(why);
    return true;
}

static char *post_json(const char *url, api_t api, const cJSON *req, int *status)
{
    cJSON *out = cJSON_Duplicate(req, true);   // req waechst mit jeder Runde weiter
    api_out(api, out);
    char *body = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (!body) return NULL;
    int len = strlen(body);
    esp_http_client_handle_t h = open_post(url, "application/json", len);
    char *resp = NULL;
    *status = 0;
    if (h) {
        if (esp_http_client_write(h, body, len) == len) resp = finish(h, status, NULL, NULL);
        else { esp_http_client_cleanup(h); }
    }
    free(body);
    return resp;
}

// ---- Spracherkennung (Voxtral) -------------------------------------------------
static void wav_header(uint8_t *h, int samples, int rate)
{
    int data = samples * 2;
    memcpy(h, "RIFF", 4);
    uint32_t v = 36 + data; memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4);
    uint16_t s = 1; memcpy(h + 20, &s, 2);          // PCM
    s = 1; memcpy(h + 22, &s, 2);                   // mono
    v = rate; memcpy(h + 24, &v, 4);
    v = rate * 2; memcpy(h + 28, &v, 4);
    s = 2; memcpy(h + 32, &s, 2);
    s = 16; memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4);
    v = data; memcpy(h + 40, &v, 4);
}

static char *transcribe(void)
{
    static const char B[] = "----schlaumeierGrenze7d1";
    enum { PRE = 5120, HEAD = 200 };       // HEAD: Platz fuer den Kopf der Datei am Ende
    char post[64];
    char *pre = heap_caps_malloc(PRE, MALLOC_CAP_SPIRAM);
    char (*hints)[64] = heap_caps_calloc(SHORTCUT_HINTS, 64, MALLOC_CAP_SPIRAM);
    if (!pre || !hints) { free(pre); free(hints); http_error(0, NULL); return NULL; }
    char model[MODEL_NAME_LEN];
    model_name(MODEL_MISTRAL_STT, model);
    int pl = snprintf(pre, PRE,
        "--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n%s\r\n"
        "--%s\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\n%s\r\n", B, model, B, lang_code());
    int nh = shortcut_hints(hints, SHORTCUT_HINTS);
    for (int i = 0; i < nh && pl + 160 + HEAD < PRE; i++)
        pl += snprintf(pre + pl, PRE - pl, "--%s\r\nContent-Disposition: form-data; name=\"context_bias\"\r\n\r\n%s\r\n", B, hints[i]);
    free(hints);
    pl += snprintf(pre + pl, PRE - pl, "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"frage.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n", B);
    int ql = snprintf(post, sizeof(post), "\r\n--%s--\r\n", B);
    uint8_t wh[44];
    wav_header(wh, s_rec_n, 16000);
    int total = pl + 44 + s_rec_n * 2 + ql;
    char ctype[80], url[256];
    api_url(API_MISTRAL_STT, model, url, sizeof(url));
    snprintf(ctype, sizeof(ctype), "multipart/form-data; boundary=%s", B);
    esp_http_client_handle_t h = open_post(url, ctype, total);
    if (!h) { free(pre); http_error(0, NULL); return NULL; }
    bool ok = esp_http_client_write(h, pre, pl) == pl && esp_http_client_write(h, (char *)wh, 44) == 44;
    free(pre);
    const char *p = (const char *)s_rec;
    int left = s_rec_n * 2;
    while (ok && left > 0) {
        int n = left > 4096 ? 4096 : left;
        ok = esp_http_client_write(h, p, n) == n;
        p += n; left -= n;
    }
    ok = ok && esp_http_client_write(h, post, ql) == ql;
    if (!ok) { esp_http_client_cleanup(h); http_error(0, NULL); return NULL; }
    int status;
    char *resp = finish(h, &status, NULL, NULL);
    if (http_error(status, resp)) { free(resp); return NULL; }
    usage_add_cost(s_rec_n / 16000.0f / 60.0f * model_price(MODEL_MISTRAL_STT).per_minute);
    cJSON *j = resp ? cJSON_Parse(resp) : NULL;
    free(resp);
    api_in(API_MISTRAL_STT, j);
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(j, "text");
    char *text = cJSON_IsString(t) ? strdup(t->valuestring) : NULL;
    cJSON_Delete(j);
    // fuehrende Leerzeichen weg
    if (text) { char *q = text; while (*q == ' ') q++; memmove(text, q, strlen(q) + 1); }
    return text;
}

// ---- Chat mit Werkzeugen --------------------------------------------------------
static cJSON *chat_tools(void)
{
    cJSON *defs = tools_definitions(), *out = cJSON_CreateArray(), *it;
    cJSON_ArrayForEach(it, defs) {
        cJSON *t = cJSON_CreateObject();
        cJSON_AddStringToObject(t, "type", "function");
        cJSON *f = cJSON_AddObjectToObject(t, "function");
        static const char *const K[] = { "name", "description", "parameters" };
        for (int i = 0; i < 3; i++) {
            cJSON *v = cJSON_GetObjectItemCaseSensitive(it, K[i]);
            if (v) cJSON_AddItemToObject(f, K[i], cJSON_Duplicate(v, true));
        }
        cJSON_AddItemToArray(out, t);
    }
    cJSON_Delete(defs);
    return out;
}

static void chat_usage(const cJSON *resp)
{
    const cJSON *u = cJSON_GetObjectItemCaseSensitive(resp, "usage");
    const cJSON *pi = cJSON_GetObjectItemCaseSensitive(u, "prompt_tokens");
    const cJSON *co = cJSON_GetObjectItemCaseSensitive(u, "completion_tokens");
    int in = cJSON_IsNumber(pi) ? pi->valueint : 0, out = cJSON_IsNumber(co) ? co->valueint : 0;
    model_price_t p = model_price(MODEL_MISTRAL_CHAT);
    usage_add_cost((in * p.text_in + out * p.text_out) / 1e6f);
    usage_add_tokens(in + out);
}

// Liefert den Antworttext (oder NULL); fuehrt Werkzeuge aus
static char *chat(const char *question, bool *end_session)
{
    cJSON *req = cJSON_CreateObject();
    char model[MODEL_NAME_LEN];
    model_name(MODEL_MISTRAL_CHAT, model);
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddNumberToObject(req, "max_tokens", 600);
    cJSON *msgs = cJSON_AddArrayToObject(req, "messages");
    cJSON *sys = cJSON_CreateObject();
    cJSON_AddStringToObject(sys, "role", "system");
    char *instr = memory_build_instructions();
    cJSON_AddStringToObject(sys, "content", instr ? instr : "");
    free(instr);
    cJSON_AddItemToArray(msgs, sys);
    memory_history_messages(msgs);   // enthaelt die aktuelle Frage schon (memory_add vorher)
    (void)question;
    cJSON_AddItemToObject(req, "tools", chat_tools());
    cJSON_AddStringToObject(req, "tool_choice", "auto");

    char *answer = NULL, url[256];
    api_url(API_MISTRAL_CHAT, model, url, sizeof(url));
    for (int round = 0; round < 5 && !s_stop; round++) {
        int status;
        char *resp = post_json(url, API_MISTRAL_CHAT, req, &status);
        if (http_error(status, resp)) { free(resp); break; }
        cJSON *j = resp ? cJSON_Parse(resp) : NULL;
        free(resp);
        if (!j) { fail(T("Mistral hat unverständlich geantwortet.", "Mistral’s answer was unreadable.", "La respuesta de Mistral no se entiende.", "La réponse de Mistral est illisible.", "La risposta di Mistral è illeggibile.")); break; }
        api_in(API_MISTRAL_CHAT, j);
        chat_usage(j);
        const cJSON *choices = cJSON_GetObjectItemCaseSensitive(j, "choices");
        const cJSON *msg = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(choices, 0), "message");
        const cJSON *calls = cJSON_GetObjectItemCaseSensitive(msg, "tool_calls");
        if (cJSON_GetArraySize(calls) > 0) {
            // Werkzeuge ausfuehren und Ergebnisse anhaengen
            cJSON_AddItemToArray(msgs, cJSON_Duplicate(msg, true));
            const cJSON *c;
            cJSON_ArrayForEach(c, calls) {
                const cJSON *fn = cJSON_GetObjectItemCaseSensitive(c, "function");
                const cJSON *nm = cJSON_GetObjectItemCaseSensitive(fn, "name");
                const cJSON *ar = cJSON_GetObjectItemCaseSensitive(fn, "arguments");
                const cJSON *id = cJSON_GetObjectItemCaseSensitive(c, "id");
                if (!cJSON_IsString(nm)) continue;
                char *args = cJSON_IsString(ar) ? strdup(ar->valuestring) : (ar ? cJSON_PrintUnformatted(ar) : strdup("{}"));
                ESP_LOGI(TAG, "Werkzeug: %s %s", nm->valuestring, args && !strstr(args, "heimatadresse") ? args : "");
                bool end = false, widget = false;
                char *res = tools_execute(nm->valuestring, args ? args : "{}", &end, &widget);
                free(args);
                if (end) *end_session = true;
                if (widget) s_widget = true;
                cJSON *tm = cJSON_CreateObject();
                cJSON_AddStringToObject(tm, "role", "tool");
                if (cJSON_IsString(id)) cJSON_AddStringToObject(tm, "tool_call_id", id->valuestring);
                cJSON_AddStringToObject(tm, "name", nm->valuestring);
                cJSON_AddStringToObject(tm, "content", res ? res : "{}");
                free(res);
                cJSON_AddItemToArray(msgs, tm);
            }
            cJSON_Delete(j);
            if (tools_no_question() || shortcut_pending()) break;
            if (mp3_wanted()) break;       // gleich spielt das MP3, mehr Antwort braucht es nicht
            continue;
        }
        const cJSON *content = cJSON_GetObjectItemCaseSensitive(msg, "content");
        if (cJSON_IsString(content)) answer = strdup(content->valuestring);
        else if (cJSON_IsArray(content)) {         // Teile: nur Text sammeln
            size_t cap = 2048, n = 0;
            answer = calloc(1, cap);
            const cJSON *part;
            cJSON_ArrayForEach(part, content) {
                const cJSON *tx = cJSON_GetObjectItemCaseSensitive(part, "text");
                if (answer && cJSON_IsString(tx)) n += snprintf(answer + n, n < cap ? cap - n : 0, "%s", tx->valuestring);
            }
        }
        cJSON_Delete(j);
        break;
    }
    cJSON_Delete(req);
    return answer;
}

// ---- Sprachausgabe (Voxtral TTS, gestreamt als WAV) ------------------------------
typedef struct {
    char *line; int line_len, line_cap;     // SSE-Zeile
    uint8_t hdr[512]; int hdr_len;          // WAV-Kopf sammeln
    bool hdr_done, is_float;
    int rate, channels, bits;
    uint8_t carry[8]; int carry_len;        // angefangenes Sample
    double pos;                             // Resampler-Position
    int16_t last;                           // letztes Sample (Resampler)
    bool started;
    long samples;
} tts_ctx_t;

static void play_samples(tts_ctx_t *c, const int16_t *pcm, int n)
{
    if (!c->started) {
        c->started = true;
        audio_play_reset_resampler();
        set_state(RT_SPEAKING, NULL);
        if (!s_widget && s_last_answer[0]) ui_answer(s_last_answer, false);
    }
    c->samples += n;
    if (c->rate == 16000) { audio_play(pcm, n); return; }
    if (c->rate == 24000) { audio_play_24k(pcm, n); return; }
    // andere Rate: linear auf 16 kHz umrechnen
    static EXT_RAM_BSS_ATTR int16_t out[1024];
    double step = c->rate / 16000.0;
    int o = 0;
    for (;;) {
        int i = (int)c->pos;
        if (i >= n) break;
        double f = c->pos - i;
        int16_t a = i == 0 ? c->last : pcm[i - 1], b = pcm[i];
        out[o++] = (int16_t)(a + (b - a) * f);
        if (o == 1024) { audio_play(out, o); o = 0; }
        c->pos += step;
    }
    c->pos -= n;
    c->last = pcm[n - 1];
    if (o) audio_play(out, o);
}

static void wav_feed(tts_ctx_t *c, const uint8_t *d, int len)
{
    if (!c->hdr_done) {
        int take = len < (int)sizeof(c->hdr) - c->hdr_len ? len : (int)sizeof(c->hdr) - c->hdr_len;
        memcpy(c->hdr + c->hdr_len, d, take);
        c->hdr_len += take;
        // Kopf auswerten: "fmt "- und "data"-Abschnitt suchen
        if (c->hdr_len < 12 || memcmp(c->hdr, "RIFF", 4)) {
            if (c->hdr_len >= 12) { ESP_LOGE(TAG, "keine WAV-Daten"); c->hdr_done = true; c->rate = 0; }
            return;
        }
        int p = 12;
        int data_at = -1;
        while (p + 8 <= c->hdr_len) {
            uint32_t sz; memcpy(&sz, c->hdr + p + 4, 4);
            if (!memcmp(c->hdr + p, "fmt ", 4) && p + 8 + 16 <= c->hdr_len) {
                uint16_t fmt, ch, bits; uint32_t rate;
                memcpy(&fmt, c->hdr + p + 8, 2); memcpy(&ch, c->hdr + p + 10, 2);
                memcpy(&rate, c->hdr + p + 12, 4); memcpy(&bits, c->hdr + p + 22, 2);
                c->is_float = fmt == 3; c->channels = ch ? ch : 1; c->rate = rate; c->bits = bits;
            }
            if (!memcmp(c->hdr + p, "data", 4)) { data_at = p + 8; break; }
            if (sz > 4096) break;
            p += 8 + sz + (sz & 1);
        }
        if (data_at < 0) {
            if (c->hdr_len == (int)sizeof(c->hdr)) { ESP_LOGE(TAG, "WAV-Kopf unlesbar"); c->hdr_done = true; c->rate = 0; }
            return;
        }
        c->hdr_done = true;
        if (!c->started) ESP_LOGI(TAG, "Sprachausgabe: %d Hz, %d Bit, %d Kanal%s", c->rate, c->bits, c->channels, c->is_float ? ", float" : "");
        // Rest nach dem Kopf ist schon Audio
        int rest = c->hdr_len - data_at;
        uint8_t tmp[512];
        memcpy(tmp, c->hdr + data_at, rest);
        if (rest > 0) wav_feed(c, tmp, rest);
        if (take < len) wav_feed(c, d + take, len - take);
        return;
    }
    if (c->rate <= 0) return;
    int bps = (c->bits / 8) * c->channels;
    if (bps <= 0 || bps > (int)sizeof(c->carry)) return;
    static EXT_RAM_BSS_ATTR int16_t pcm[512];
    int n = 0;
    uint8_t frame[8];
    int i = 0;
    while (i < len) {
        // angefangenes Sample vervollstaendigen
        int need = bps - c->carry_len;
        int take = len - i < need ? len - i : need;
        memcpy(c->carry + c->carry_len, d + i, take);
        c->carry_len += take;
        i += take;
        if (c->carry_len < bps) break;
        memcpy(frame, c->carry, bps);
        c->carry_len = 0;
        int16_t v;
        if (c->is_float && c->bits == 32) {
            float f; memcpy(&f, frame, 4);
            if (f > 1) f = 1;
            if (f < -1) f = -1;
            v = (int16_t)(f * 32767);
        } else if (c->bits == 16) {
            memcpy(&v, frame, 2);
        } else if (c->bits == 32) {
            int32_t w; memcpy(&w, frame, 4); v = w >> 16;
        } else if (c->bits == 24) {
            v = (int16_t)(frame[1] | (frame[2] << 8));
        } else {
            v = (int16_t)((frame[0] - 128) << 8);
        }
        pcm[n++] = v;
        if (n == 512) { play_samples(c, pcm, n); n = 0; }
    }
    if (n) play_samples(c, pcm, n);
}

static void handle_line(tts_ctx_t *c, char *l)
{
    while (*l == ' ') l++;
    if (!strncmp(l, "data:", 5)) l += 5;
    while (*l == ' ') l++;
    if (*l != '{') return;
    cJSON *j = cJSON_Parse(l);
    api_in(API_MISTRAL_TTS, j);
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(j, "audio_data");
    if (cJSON_IsString(a)) {
        size_t in = strlen(a->valuestring), olen = 0, cap = in * 3 / 4 + 4;
        uint8_t *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
        if (buf && mbedtls_base64_decode(buf, cap, &olen, (const unsigned char *)a->valuestring, in) == 0) {
            // falls jedes Stueck eine eigene WAV-Datei ist: Kopf neu lesen
            if (c->hdr_done && olen >= 12 && !memcmp(buf, "RIFF", 4) && !memcmp(buf + 8, "WAVE", 4)) {
                c->hdr_done = false; c->hdr_len = 0; c->carry_len = 0;
            }
            wav_feed(c, buf, olen);
        }
        free(buf);
    }
    cJSON_Delete(j);
}

static bool tts_sink(const char *data, int len, void *ctx)
{
    tts_ctx_t *c = ctx;
    for (int i = 0; i < len; i++) {
        if (data[i] == '\n') {
            if (c->line_len) { c->line[c->line_len] = 0; handle_line(c, c->line); }
            c->line_len = 0;
            continue;
        }
        if (c->line_len + 2 > c->line_cap) {
            int cap = c->line_cap ? c->line_cap * 2 : 65536;
            char *n = heap_caps_realloc(c->line, cap, MALLOC_CAP_SPIRAM);
            if (!n) return false;
            c->line = n;
            c->line_cap = cap;
        }
        c->line[c->line_len++] = data[i];
    }
    return !s_stop;
}

static bool speak(const char *text)
{
    cJSON *req = cJSON_CreateObject();
    char model[MODEL_NAME_LEN];
    model_name(MODEL_MISTRAL_TTS, model);
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddStringToObject(req, "input", text);
    cJSON_AddStringToObject(req, "voice_id", lang_mistral_voice());
    cJSON_AddStringToObject(req, "response_format", "wav");
    cJSON_AddBoolToObject(req, "stream", true);
    char url[256];
    api_url(API_MISTRAL_TTS, model, url, sizeof(url));
    api_out(API_MISTRAL_TTS, req);
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) return false;
    int len = strlen(body);
    esp_http_client_handle_t h = open_post(url, "application/json", len);
    if (!h) { free(body); http_error(0, NULL); return false; }
    bool wrote = esp_http_client_write(h, body, len) == len;
    free(body);
    if (!wrote) { esp_http_client_cleanup(h); http_error(0, NULL); return false; }
    tts_ctx_t *c = heap_caps_calloc(1, sizeof(tts_ctx_t), MALLOC_CAP_SPIRAM);
    if (!c) { esp_http_client_cleanup(h); return false; }
    int status;
    char *err = finish(h, &status, tts_sink, c);
    if (c->line_len) { c->line[c->line_len] = 0; handle_line(c, c->line); }   // letzte Zeile ohne \n
    bool ok = !http_error(status, err) && c->samples > 0;
    if (ok) ESP_LOGI(TAG, "Sprachausgabe: %.1f s", c->rate ? (float)c->samples / c->rate : 0);
    usage_add_cost(strlen(text) * model_price(MODEL_MISTRAL_TTS).per_mchar / 1e6f);
    free(err);
    free(c->line);
    free(c);
    return ok;
}

// ---- Zuhoeren: Pegel-basierte Erkennung von Anfang und Ende ---------------------
typedef enum { L_TIMEOUT, L_SPOKE, L_STOP } listen_t;

static listen_t listen_for(int timeout_ms, bool followup)
{
    static EXT_RAM_BSS_ATTR int16_t ring[PREROLL_FRAMES][FRAME];
    int ring_n = 0, ring_pos = 0;
    int16_t f[FRAME];
    float floor_db = 0;
    int frames = 0, voiced = 0, silent = 0;
    bool speech = false;
    int64_t t0 = esp_timer_get_time();
    s_rec_n = 0;
    xStreamBufferReset(s_up);
    s_listening = true;
    while (!s_stop) {
        if (xStreamBufferReceive(s_up, f, sizeof(f), pdMS_TO_TICKS(50)) != sizeof(f)) {
            if (!speech && esp_timer_get_time() - t0 > (int64_t)timeout_ms * 1000) { s_listening = false; return L_TIMEOUT; }
            continue;
        }
        double e = 0;
        for (int i = 0; i < FRAME; i++) e += (double)f[i] * f[i];
        float db = 10.0f * log10f((float)(e / FRAME) + 1.0f);
        if (frames++ == 0) floor_db = db;
        bool loud = db > floor_db + 12 && db > 42;
        if (!speech) {
            // Grundrauschen langsam nachfuehren
            if (db < floor_db) floor_db = db;
            else if (!loud) floor_db += (db - floor_db) * 0.05f;
            memcpy(ring[ring_pos], f, sizeof(f));
            ring_pos = (ring_pos + 1) % PREROLL_FRAMES;
            if (ring_n < PREROLL_FRAMES) ring_n++;
            voiced = loud ? voiced + 1 : 0;
            if (voiced >= START_FRAMES) {
                speech = true;
                silent = 0;
                // Vorlauf in die Aufnahme
                for (int k = 0; k < ring_n; k++) {
                    int idx = (ring_pos - ring_n + k + PREROLL_FRAMES) % PREROLL_FRAMES;
                    memcpy(s_rec + s_rec_n, ring[idx], sizeof(f));
                    s_rec_n += FRAME;
                }
                if (followup || s_state != RT_LISTENING) set_state(RT_LISTENING, LISTEN_TXT);
            } else if (esp_timer_get_time() - t0 > (int64_t)timeout_ms * 1000) {
                s_listening = false;
                return L_TIMEOUT;
            }
            continue;
        }
        if (s_rec_n + FRAME <= REC_MAX) { memcpy(s_rec + s_rec_n, f, sizeof(f)); s_rec_n += FRAME; }
        silent = loud ? 0 : silent + 1;
        if (silent >= END_SILENCE || s_rec_n + FRAME > REC_MAX) break;
    }
    s_listening = false;
    if (s_stop) return L_STOP;
    s_rec_n -= (END_SILENCE - 10) * FRAME;            // Stille am Ende weitgehend abschneiden
    if (s_rec_n < FRAME * 10) s_rec_n = FRAME * 10;
    ESP_LOGI(TAG, "Frage aufgenommen: %.1f s", s_rec_n / 16000.0f);
    return L_SPOKE;
}

// ---- Ablauf einer Sitzung --------------------------------------------------------
static void session(void)
{
    bool answered = false, end_after = false;
    int64_t t_start = esp_timer_get_time();
    tools_session_begin();
    shortcut_set(SC_NONE);
    wake_set_streaming(true);
    set_state(RT_LISTENING, LISTEN_TXT);
    while (!s_stop && esp_timer_get_time() - t_start < 180000000LL) {
        listen_t l = listen_for(answered ? FOLLOWUP_MS : FIRST_SPEECH_MS, answered);
        if (l != L_SPOKE) {
            if (l == L_TIMEOUT) audio_tone(TONE_CLOSE);   // nichts gehoert, ab jetzt wieder das Wake Word
            break;
        }
        set_state(RT_THINKING, NULL);
        char *q = transcribe();
        if (s_stop) { free(q); break; }
        shortcut_t sc = shortcut_match(q);
        if (sc) {                         // "Einkaufsliste": gleich anzeigen, ohne Antwort
            ESP_LOGI(TAG, "Kurzbefehl: %s", q);
            shortcut_set(sc);
            s_user_end = true;
            free(q);
            break;
        }
        int v = rt_judge_transcript(q);
        if (v == 2) {                     // Verabschiedung
            ESP_LOGI(TAG, "Verabschiedung: %s", q);
            audio_tone(TONE_BYE);
            s_user_end = true;
            free(q);
            break;
        }
        if (v == 1) {                     // Geraeusch, Fuellwort
            ESP_LOGI(TAG, "keine Frage erkannt: %s", q ? q : "(nichts)");
            audio_tone(TONE_CLOSE);
            free(q);
            break;
        }
        ESP_LOGI(TAG, "Du: %s", q);
        memory_add('U', q);
        usage_count_question();
        if (usage_limit_reached()) end_after = true;
        s_widget = false;
        s_last_answer[0] = 0;
        bool end = false;
        char *a = chat(q, &end);
        free(q);
        if (end) end_after = true;
        if (s_stop) { free(a); break; }
        if (shortcut_pending()) { free(a); s_user_end = true; break; }
        if (tools_no_question()) { free(a); audio_tone(TONE_CLOSE); break; }
        if (mp3_wanted()) { free(a); memory_add('A', mp3_wanted()); usage_save(); break; }
        if (!a || !a[0]) { free(a); if (s_state != RT_FAILED) fail(T("Mistral hat keine Antwort geliefert.", "Mistral gave no answer.", "Mistral no ha respondido.", "Mistral n’a pas répondu.", "Mistral non ha risposto.")); break; }
        ESP_LOGI(TAG, "Schlaumeier: %s", a);
        memory_add('A', a);
        snprintf(s_last_answer, sizeof(s_last_answer), "%s", a);
        if (!speak(a) && !s_stop && s_state != RT_FAILED) {
            // ohne Ton wenigstens anzeigen
            if (!s_widget) ui_answer(a, false);
        }
        free(a);
        usage_save();
        answered = true;
        if (s_stop || s_state == RT_FAILED) break;
        // Ausreden lassen, dann Rueckfrage anbieten
        while (!s_stop && audio_is_playing()) vTaskDelay(pdMS_TO_TICKS(50));
        if (end_after || !g_cfg.rueckfrage) break;
        set_state(RT_FOLLOWUP, NULL);
        audio_tone(TONE_WAKE);            // jetzt sprechen
        vTaskDelay(pdMS_TO_TICKS(300));
        set_state(RT_FOLLOWUP, "bereit");
    }
    wake_set_streaming(false);
}

static void chain_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        session();
        bool failed = s_state == RT_FAILED;
        s_active = false;
        if (!failed) set_state(RT_ENDED, NULL);
    }
}

static TaskHandle_t s_task;

void chain_init(rt_state_cb_t cb)
{
    s_cb = cb;
    uint8_t *store = heap_caps_malloc(UP_BUF_BYTES + 1, MALLOC_CAP_SPIRAM);
    StaticStreamBuffer_t *sb = heap_caps_malloc(sizeof(StaticStreamBuffer_t), MALLOC_CAP_INTERNAL);
    s_up = xStreamBufferCreateStatic(UP_BUF_BYTES, FRAME * 2, store, sb);
    s_rec = heap_caps_malloc(REC_MAX * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    xTaskCreatePinnedToCore(chain_task, "mistral", 12288, NULL, 5, &s_task, tskNO_AFFINITY);
}

bool chain_start(void)
{
    if (s_active) return true;
    if (!s_rec || !s_up) return false;
    s_stop = false;
    s_user_end = false;
    s_widget = false;
    s_last_answer[0] = 0;
    s_active = true;
    usage_session_begin();
    xTaskNotifyGive(s_task);
    return true;
}

void chain_stop(void) { s_user_end = true; s_stop = true; audio_stop(); }
bool chain_active(void) { return s_active; }
bool chain_user_ended(void) { return s_user_end; }
const char *chain_last_answer(void) { return s_last_answer; }
bool chain_widget_this_turn(void) { return s_widget; }

void chain_push_audio(const int16_t *pcm, int samples)
{
    if (!s_active || !s_listening) return;
    if (xStreamBufferSpacesAvailable(s_up) < (size_t)samples * 2) return;
    xStreamBufferSend(s_up, pcm, samples * 2, 0);
}
