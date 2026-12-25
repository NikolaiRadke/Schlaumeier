// Mistral und eigene Anbieter (ANBIETER=mistral oder eigen) als Kette: Sie haben keine
// Sprach-Schnittstelle fuer kleine Geraete. Darum hier Schritt fuer Schritt:
//   Mikrofon -> eigene Spracherkennung des Endes (Pegel) -> WAV
//   -> Voxtral Transcribe (Text) -> Mistral Chat mit Werkzeugen (Antworttext)
//   -> Voxtral TTS (gestreamt, WAV) -> Lautsprecher
// Eigene Anbieter (own.h) sprechen dafuer die Schnittstelle von OpenAI: Transkription,
// Chat Completions und Sprachausgabe als WAV.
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
#include "freertos/idf_additions.h"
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
#include "skills.h"
#include "mp3.h"
#include "ui.h"
#include "realtime.h"
#include "chain.h"
#include "lang.h"
#include "models.h"
#include "api.h"
#include "own.h"

static const char *TAG = "kette";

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
static int64_t s_t_asked, s_t_heard;      // Ende der Frage, Abschrift da (0 = schon gemeldet)
static bool s_own;                        // eigener Anbieter statt Mistral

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

#define TIMEOUT_MS       30000
#define TIMEOUT_OWN_MS   180000           // zu Hause muss das Modell vielleicht erst geladen werden

// Adresse des Schritts; meldet selbst, wenn die eigene nicht taugt
static bool step_url(own_step_t step, const char *model, char *url, size_t len)
{
    static const api_t API[OWN_N] = { API_MISTRAL_CHAT, API_MISTRAL_STT, API_MISTRAL_TTS };
    if (!s_own) { api_url(API[step], model, url, len); return true; }
    if (own_url(step, url, len)) return true;
    static char why[200];
    char host[80];
    own_host(step, host, sizeof(host));
    snprintf(why, sizeof(why), T("Die Adresse %s stimmt nicht. Bitte in der Konfiguration prüfen. Im Internet geht nur https.", "The address %s is not valid. Please check the settings. Outside your home network it needs https.", "La dirección %s no es correcta. Revisa la configuración. Fuera de tu red doméstica necesita https.", "L’adresse %s n’est pas correcte. Vérifie la configuration. Hors de ton réseau local, il faut https.", "L’indirizzo %s non è corretto. Controlla le impostazioni. Fuori dalla rete di casa serve https."), host);
    fail(why);
    return false;
}

static esp_http_client_handle_t open_post(const char *url, own_step_t step, const char *ctype, int len)
{
    char auth[230];
    const char *key = s_own ? own_key(step) : g_cfg.mistral_key;
    snprintf(auth, sizeof(auth), "Bearer %s", key);
    esp_http_client_config_t c = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = s_own && own_local(step) ? 8000 : TIMEOUT_MS,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    if (key[0]) esp_http_client_set_header(h, "Authorization", auth);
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
    // In kurzen Schritten warten, damit die Taste auch hier sofort abbricht
    int64_t end = esp_timer_get_time() + (s_own ? TIMEOUT_OWN_MS : TIMEOUT_MS) * 1000LL;
    int64_t hd;
    // meldet sonst jeden Warteschritt; das ausfuehrliche Log (console.c) stellt es wieder an
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_ERROR);
    esp_http_client_set_timeout_ms(h, 500);
    do hd = esp_http_client_fetch_headers(h);
    while (hd == -ESP_ERR_HTTP_EAGAIN && !s_stop && esp_timer_get_time() < end);
    esp_http_client_set_timeout_ms(h, TIMEOUT_MS);
    *status = hd < 0 ? 0 : esp_http_client_get_status_code(h);
    if (hd < 0) { esp_http_client_cleanup(h); return NULL; }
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

static bool http_error(own_step_t step, int status, const char *body)
{
    if (status == 200) return false;
    if (s_stop) return true;              // abgebrochen, kein Fehler
    static char why[200];
    char who[80] = "Mistral";
    if (s_own) own_host(step, who, sizeof(who));
    if (status == 401 || status == 403) snprintf(why, sizeof(why), T("%s lehnt den API-Key ab. Bitte in der Konfiguration prüfen.", "%s rejects the API key. Please check the settings.", "%s rechaza la clave API. Revisa la configuración.", "%s refuse la clé API. Vérifie la configuration.", "%s rifiuta la chiave API. Controlla le impostazioni."), who);
    else if (status == 429) snprintf(why, sizeof(why), T("%s meldet: Limit oder Guthaben erschöpft.", "%s says: limit or credit used up.", "%s dice: límite o saldo agotado.", "%s signale : limite ou crédit épuisé.", "%s segnala: limite o credito esaurito."), who);
    else if (status <= 0) snprintf(why, sizeof(why), T("Keine Antwort von %s.", "No answer from %s.", "%s no responde.", "Pas de réponse de %s.", "Nessuna risposta da %s."), who);
    else if (s_own && model_error(status, body)) snprintf(why, sizeof(why), T("%s kennt das Modell oder die Adresse nicht. Bitte in der Konfiguration prüfen.", "%s doesn’t know the model or the address. Please check the settings.", "%s no conoce el modelo o la dirección. Revisa la configuración.", "%s ne connaît pas le modèle ou l’adresse. Vérifie la configuration.", "%s non conosce il modello o l’indirizzo. Controlla le impostazioni."), who);
    else if (model_error(status, body)) model_gone(why, sizeof(why));
    else {
        snprintf(why, sizeof(why), T("%s meldet Fehler %d.", "%s reports error %d.", "%s informa del error %d.", "%s signale l’erreur %d.", "%s segnala l’errore %d."), who, status);
        if (!s_own) models_refresh();     // vielleicht umgestellt, siehe Anbieter-Datei
    }
    if (body) ESP_LOGE(TAG, "HTTP %d: %.300s", status, body);
    fail(why);
    return true;
}

// Chat-Anfrage
static char *post_chat(const char *url, const cJSON *req, int *status)
{
    cJSON *out = cJSON_Duplicate(req, true);   // req waechst mit jeder Runde weiter
    if (!s_own) api_out(API_MISTRAL_CHAT, out);
    char *body = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (!body) return NULL;
    int len = strlen(body);
    esp_http_client_handle_t h = open_post(url, OWN_CHAT, "application/json", len);
    char *resp = NULL;
    *status = 0;
    if (h) {
        if (esp_http_client_write(h, body, len) == len) resp = finish(h, status, NULL, NULL);
        else { esp_http_client_cleanup(h); }
    }
    free(body);
    return resp;
}

static void step_model(own_step_t step, char out[80])
{
    static const model_role_t ROLE[OWN_N] = { MODEL_MISTRAL_CHAT, MODEL_MISTRAL_STT, MODEL_MISTRAL_TTS };
    if (s_own) strcpy(out, g_own.model[step]);
    else model_name(ROLE[step], out);
}

// ---- Spracherkennung -------------------------------------------------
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
    if (!pre || !hints) { free(pre); free(hints); http_error(OWN_STT, 0, NULL); return NULL; }
    char model[80], url[256];
    step_model(OWN_STT, model);
    if (!step_url(OWN_STT, model, url, sizeof(url))) { free(pre); free(hints); return NULL; }
    int pl = snprintf(pre, PRE,
        "--%s\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n%s\r\n"
        "--%s\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\n%s\r\n", B, model, B, lang_code());
    int nh = shortcut_hints(hints, SHORTCUT_HINTS);
    if (s_own && nh) {                     // OpenAI und Whisper: ein Satz mit den Woertern
        pl += snprintf(pre + pl, PRE - pl, "--%s\r\nContent-Disposition: form-data; name=\"prompt\"\r\n\r\n", B);
        for (int i = 0; i < nh && i < 24; i++) pl += snprintf(pre + pl, PRE - pl, "%s%s", hints[i], i + 1 < nh && i < 23 ? ", " : ".\r\n");
    }
    for (int i = 0; !s_own && i < nh && pl + 160 + HEAD < PRE; i++)
        pl += snprintf(pre + pl, PRE - pl, "--%s\r\nContent-Disposition: form-data; name=\"context_bias\"\r\n\r\n%s\r\n", B, hints[i]);
    free(hints);
    pl += snprintf(pre + pl, PRE - pl, "--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"frage.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n", B);
    int ql = snprintf(post, sizeof(post), "\r\n--%s--\r\n", B);
    uint8_t wh[44];
    wav_header(wh, s_rec_n, 16000);
    int total = pl + 44 + s_rec_n * 2 + ql;
    char ctype[80];
    snprintf(ctype, sizeof(ctype), "multipart/form-data; boundary=%s", B);
    esp_http_client_handle_t h = open_post(url, OWN_STT, ctype, total);
    if (!h) { free(pre); http_error(OWN_STT, 0, NULL); return NULL; }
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
    if (!ok) { esp_http_client_cleanup(h); http_error(OWN_STT, 0, NULL); return NULL; }
    int status;
    char *resp = finish(h, &status, NULL, NULL);
    if (http_error(OWN_STT, status, resp)) { free(resp); return NULL; }
    if (!s_own) usage_add_cost(s_rec_n / 16000.0f / 60.0f * model_price(MODEL_MISTRAL_STT).per_minute);
    cJSON *j = resp ? cJSON_Parse(resp) : NULL;
    free(resp);
    if (!s_own) api_in(API_MISTRAL_STT, j);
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
    if (!s_own) {
        model_price_t p = model_price(MODEL_MISTRAL_CHAT);
        usage_add_cost((in * p.text_in + out * p.text_out) / 1e6f);
    }
    usage_add_tokens(in + out);
}

// Anfrage mit Anweisungen, Verlauf und Werkzeugen
static cJSON *chat_request(const char *model, int max_tokens)
{
    cJSON *req = cJSON_CreateObject();
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddNumberToObject(req, "max_tokens", max_tokens);
    cJSON *msgs = cJSON_AddArrayToObject(req, "messages");
    cJSON *sys = cJSON_CreateObject();
    cJSON_AddStringToObject(sys, "role", "system");
    // Lokale Server merken sich den Anfang der letzten Anfrage und lesen nur Neues. Darum steht
    // bei eigenen Anbietern die Uhrzeit nicht hier, sondern bei der Frage (own_question).
    char *instr = memory_build_instructions(!s_own);
    cJSON_AddStringToObject(sys, "content", instr ? instr : "");
    free(instr);
    cJSON_AddItemToArray(msgs, sys);
    if (!s_own) memory_history_messages(msgs);
    cJSON_AddItemToObject(req, "tools", chat_tools());
    cJSON_AddStringToObject(req, "tool_choice", "auto");
    return req;
}

static const char *msg_str(const cJSON *m, const char *key)
{
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(m, key));
    return v ? v : "";
}

// Eigener Anbieter: Verlauf, Uhrzeit und Frage stehen zusammen in einer einzigen Nachricht. Ollama
// setzt die Werkzeuge bei manchen Modellen vor die letzte Frage; steht davor noch der Verlauf, liest
// der Server sie jedes Mal neu. Manche Modelle verlangen ausserdem, dass sich Frage und Antwort
// strikt abwechseln, das geht nach einem Abbruch sonst schief.
static cJSON *own_question(void)
{
    cJSON *h = cJSON_CreateArray();
    memory_history_messages(h);
    int n = cJSON_GetArraySize(h);
    size_t cap = 600;
    const cJSON *m;
    cJSON_ArrayForEach(m, h) cap += strlen(msg_str(m, "content")) + 16;
    char *b = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM), *now = memory_now();
    cJSON *q = cJSON_CreateObject();
    cJSON_AddStringToObject(q, "role", "user");
    if (b) {
        size_t o = 0;
        bool any = false;
        for (int i = 0; i + 1 < n; i++) {
            m = cJSON_GetArrayItem(h, i);
            bool user = !strcmp(msg_str(m, "role"), "user");
            if (user && !strcmp(msg_str(cJSON_GetArrayItem(h, i + 1), "role"), "user")) continue;   // blieb ohne Antwort
            if (!any) o += snprintf(b + o, cap - o, "%s", M("Bisheriges Gespräch, nur zur Erinnerung:\n", "Conversation so far, for reference only:\n"));
            any = true;
            o += snprintf(b + o, cap - o, "%s: %s\n", user ? M("Nutzer", "User") : M("Du", "You"), msg_str(m, "content"));
        }
        if (any) o += snprintf(b + o, cap - o, "\n");
        if (now && now[0]) o += snprintf(b + o, cap - o, "%s\n", now);
        snprintf(b + o, cap - o, "%s%s", any ? M("Neue Frage: ", "New question: ") : "", n ? msg_str(cJSON_GetArrayItem(h, n - 1), "content") : "");
        cJSON_AddStringToObject(q, "content", b);
    }
    free(b);
    free(now);
    cJSON_Delete(h);
    return q;
}

// Werkzeug ausfuehren und das Ergebnis an die Nachrichten haengen
static void run_tool(cJSON *msgs, const char *id, const char *name, const char *args, bool *end_session)
{
    ESP_LOGI(TAG, "Werkzeug: %s %s", name, !strstr(args, "heimatadresse") ? args : "");
    bool end = false, widget = false;
    char *res = tools_execute(name, args, &end, &widget);
    if (end) *end_session = true;
    if (widget) s_widget = true;
    cJSON *tm = cJSON_CreateObject();
    cJSON_AddStringToObject(tm, "role", "tool");
    if (id) cJSON_AddStringToObject(tm, "tool_call_id", id);
    cJSON_AddStringToObject(tm, "name", name);
    cJSON_AddStringToObject(tm, "content", res ? res : "{}");
    free(res);
    cJSON_AddItemToArray(msgs, tm);
}

// "Skill Fußball": Kleine Modelle uebersehen das gern und erfinden dann etwas. Darum steht der
// Aufruf schon in der Anfrage, als haette das Modell ihn selbst gemacht.
static void start_skill(cJSON *msgs, const char *id, bool *end_session)
{
    static const char CALL[] = "skill0001";       // Mistral verlangt genau 9 Zeichen
    char args[SKILL_ID_MAX + 16];
    snprintf(args, sizeof(args), "{\"name\":\"%s\"}", id);
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "role", "assistant");
    cJSON_AddStringToObject(m, "content", "");
    cJSON *c = cJSON_CreateObject();
    cJSON_AddStringToObject(c, "id", CALL);
    cJSON_AddStringToObject(c, "type", "function");
    cJSON *f = cJSON_AddObjectToObject(c, "function");
    cJSON_AddStringToObject(f, "name", "skill");
    cJSON_AddStringToObject(f, "arguments", args);
    cJSON_AddItemToArray(cJSON_AddArrayToObject(m, "tool_calls"), c);
    cJSON_AddItemToArray(msgs, m);
    run_tool(msgs, CALL, "skill", args, end_session);
}

// Liefert den Antworttext (oder NULL); fuehrt Werkzeuge aus. Die Frage steht schon im Verlauf.
static char *chat(const char *question, const char *skill, bool *end_session)
{
    char model[80], *answer = NULL, url[256];
    step_model(OWN_CHAT, model);
    if (!step_url(OWN_CHAT, model, url, sizeof(url))) return NULL;
    cJSON *req = chat_request(model, 600), *msgs = cJSON_GetObjectItemCaseSensitive(req, "messages");
    if (s_own) {
        char id[SKILL_ID_MAX + 1];
        cJSON_AddItemToArray(msgs, own_question());
        if (!skill && skills_called(question, id)) start_skill(msgs, id, end_session);
    }
    if (skill) start_skill(msgs, skill, end_session);
    int failed = 0;
    for (int round = 0; round < 5 && !s_stop; round++) {
        int status;
        char *resp = post_chat(url, req, &status);
        if (s_own && status == 400 && resp && strstr(resp, "max_completion_tokens") && cJSON_HasObjectItem(req, "max_tokens")) {
            // neuere Modelle von OpenAI kennen nur den neuen Namen
            cJSON_AddItemToObject(req, "max_completion_tokens", cJSON_DetachItemFromObject(req, "max_tokens"));
            free(resp);
            continue;
        }
        if (s_own && status >= 500 && failed < 2) {
            // Ollama meldet Fehler 500, wenn sich ein kleines Modell ein Werkzeug ausdenkt: noch
            // einmal fragen, dann ohne Werkzeuge
            ESP_LOGW(TAG, "HTTP %d, neuer Versuch: %.200s", status, resp ? resp : "");
            free(resp);
            if (++failed == 2) {
                cJSON_DeleteItemFromObject(req, "tools");
                cJSON_DeleteItemFromObject(req, "tool_choice");
            }
            continue;
        }
        if (http_error(OWN_CHAT, status, resp)) { free(resp); break; }
        cJSON *j = resp ? cJSON_Parse(resp) : NULL;
        free(resp);
        if (!j) { fail(T("Die Antwort des KI-Anbieters ist unlesbar.", "The AI provider’s answer was unreadable.", "La respuesta del proveedor de IA no se entiende.", "La réponse du fournisseur d’IA est illisible.", "La risposta del fornitore di IA è illeggibile.")); break; }
        if (!s_own) api_in(API_MISTRAL_CHAT, j);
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
                run_tool(msgs, cJSON_GetStringValue(id), nm->valuestring, args ? args : "{}", end_session);
                free(args);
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
    if (s_own && answer) own_clean(answer);
    return answer;
}

// ---- Vorwaermen: ein Server im Heimnetz laedt das Modell und liest die Anweisungen schon, bevor
// die Frage fertig ist. Im Netz wuerde das nur kosten.
#define WARM_US          (4 * 60 * 1000000LL)      // Ollama behaelt ein Modell 5 Minuten im Speicher
typedef struct { char url[256]; char *body; } warm_t;
static volatile bool s_warming, s_warm_req;
static int64_t s_last_chat = -WARM_US;             // letzte Antwort des Modells

static void warm_task(void *arg)
{
    warm_t *w = arg;
    int len = strlen(w->body);
    int64_t t0 = esp_timer_get_time();
    esp_http_client_handle_t h = open_post(w->url, OWN_CHAT, "application/json", len);
    if (h) {
        // Bis zur Antwort warten: Trennt man die Verbindung, bricht Ollama ab
        esp_http_client_set_timeout_ms(h, TIMEOUT_OWN_MS);
        int status = 0;
        if (esp_http_client_write(h, w->body, len) == len && esp_http_client_fetch_headers(h) >= 0) status = esp_http_client_get_status_code(h);
        if (status == 200) s_last_chat = esp_timer_get_time();
        ESP_LOGI(TAG, "vorgewaermt: HTTP %d nach %.1f s", status, (esp_timer_get_time() - t0) / 1e6f);
        esp_http_client_cleanup(h);
    }
    free(w->body);
    free(w);
    s_warming = false;
    vTaskDeleteWithCaps(NULL);
}

static void warm_up(void)
{
    if (!s_own || s_warming || !own_local(OWN_CHAT) || esp_timer_get_time() - s_last_chat < WARM_US) return;
    warm_t *w = calloc(1, sizeof(warm_t));
    if (!w || !own_url(OWN_CHAT, w->url, sizeof(w->url))) { free(w); return; }
    cJSON *req = chat_request(g_own.model[OWN_CHAT], 1), *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "role", "user");
    cJSON_AddStringToObject(m, "content", "Hallo");
    cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(req, "messages"), m);
    w->body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    s_warming = true;
    if (!w->body || xTaskCreateWithCaps(warm_task, "warm", 6144, w, 3, NULL, MALLOC_CAP_SPIRAM) != pdPASS) {
        free(w->body);
        free(w);
        s_warming = false;
        return;
    }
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
        if (s_t_asked && s_t_heard)
            ESP_LOGI(TAG, "Wartezeit nach der Frage: Abschrift %d ms, dann erster Ton %d ms",
                     (int)((s_t_heard - s_t_asked) / 1000), (int)((esp_timer_get_time() - s_t_heard) / 1000));
        s_t_asked = s_t_heard = 0;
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

// Eigener Anbieter: die Antwort ist die WAV-Datei selbst
static bool wav_sink(const char *data, int len, void *ctx)
{
    tts_ctx_t *c = ctx;
    wav_feed(c, (const uint8_t *)data, len);
    return !s_stop && !(c->hdr_done && c->rate <= 0);
}

static bool speak(const char *text)
{
    char model[80], url[256];
    step_model(OWN_TTS, model);
    if (!step_url(OWN_TTS, model, url, sizeof(url))) return false;
    cJSON *req = cJSON_CreateObject();
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddStringToObject(req, "input", text);
    cJSON_AddStringToObject(req, "response_format", "wav");
    if (s_own) cJSON_AddStringToObject(req, "voice", g_own.voice);
    else {
        cJSON_AddStringToObject(req, "voice_id", lang_mistral_voice());
        cJSON_AddBoolToObject(req, "stream", true);
        api_out(API_MISTRAL_TTS, req);
    }
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) return false;
    int len = strlen(body);
    esp_http_client_handle_t h = open_post(url, OWN_TTS, "application/json", len);
    if (!h) { free(body); http_error(OWN_TTS, 0, NULL); return false; }
    bool wrote = esp_http_client_write(h, body, len) == len;
    free(body);
    if (!wrote) { esp_http_client_cleanup(h); http_error(OWN_TTS, 0, NULL); return false; }
    tts_ctx_t *c = heap_caps_calloc(1, sizeof(tts_ctx_t), MALLOC_CAP_SPIRAM);
    if (!c) { esp_http_client_cleanup(h); return false; }
    int status;
    char *err = finish(h, &status, s_own ? wav_sink : tts_sink, c);
    if (c->line_len) { c->line[c->line_len] = 0; handle_line(c, c->line); }   // letzte Zeile ohne \n
    bool ok = !http_error(OWN_TTS, status, err) && c->samples > 0;
    if (ok) ESP_LOGI(TAG, "Sprachausgabe: %.1f s", c->rate ? (float)c->samples / c->rate : 0);
    if (!s_own) usage_add_cost(strlen(text) * model_price(MODEL_MISTRAL_TTS).per_mchar / 1e6f);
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
static char s_skill[SKILL_ID_MAX + 1], s_skill_name[64];   // faengt von selbst mit diesem Skill an

// Zuhoeren und abschreiben. NULL = Gespraech zu Ende (nichts gehoert, Kurzbefehl, Verabschiedung)
static char *ask(bool answered)
{
    listen_t l = listen_for(answered ? FOLLOWUP_MS : FIRST_SPEECH_MS, answered);
    if (l != L_SPOKE) {
        if (l == L_TIMEOUT) audio_tone(TONE_CLOSE);   // nichts gehoert, ab jetzt wieder das Wake Word
        return NULL;
    }
    set_state(RT_THINKING, NULL);
    s_t_asked = esp_timer_get_time();
    char *q = transcribe();
    s_t_heard = esp_timer_get_time();
    if (s_stop) { free(q); return NULL; }
    shortcut_t sc = shortcut_match(q);
    if (sc) {                         // "Einkaufsliste": gleich anzeigen, ohne Antwort
        ESP_LOGI(TAG, "Kurzbefehl: %s", q);
        shortcut_set(sc);
        s_user_end = true;
        free(q);
        return NULL;
    }
    int v = rt_judge_transcript(q);
    if (v == 2) {                     // Verabschiedung
        ESP_LOGI(TAG, "Verabschiedung: %s", q);
        audio_tone(TONE_BYE);
        s_user_end = true;
        free(q);
        return NULL;
    }
    if (v == 1) {                     // Geraeusch, Fuellwort
        ESP_LOGI(TAG, "keine Frage erkannt: %s", q ? q : "(nichts)");
        audio_tone(TONE_CLOSE);
        free(q);
        return NULL;
    }
    return q;
}

static void session(void)
{
    bool answered = false, end_after = false;
    int64_t t_start = esp_timer_get_time();
    tools_session_begin();
    shortcut_set(SC_NONE);
    wake_set_streaming(true);
    bool planned = s_skill[0];                    // mit dem Skill anfangen, ohne zuzuhoeren
    set_state(planned ? RT_THINKING : RT_LISTENING, planned ? NULL : LISTEN_TXT);
    if (!planned) warm_up();
    while (!s_stop && esp_timer_get_time() - t_start < 180000000LL) {
        char *q;
        if (planned && !answered) {
            q = calloc(1, 80);
            if (!q) break;
            snprintf(q, 80, "Skill %s", s_skill_name);
        } else if (!(q = ask(answered))) break;
        ESP_LOGI(TAG, "Du: %s", q);
        memory_add('U', q);
        usage_count_question();
        if (s_own) usage_add_cost(g_own.price);
        if (usage_limit_reached()) end_after = true;
        s_widget = false;
        s_last_answer[0] = 0;
        bool end = false;
        char *a = chat(q, planned && !answered ? s_skill : NULL, &end);
        if (a) s_last_chat = esp_timer_get_time();
        free(q);
        if (end) end_after = true;
        if (s_stop) { free(a); break; }
        if (shortcut_pending()) { free(a); s_user_end = true; break; }
        if (tools_no_question()) { free(a); audio_tone(TONE_CLOSE); break; }
        if (mp3_wanted()) { free(a); memory_add('A', mp3_wanted()); usage_save(); break; }
        if (!a || !a[0]) { free(a); if (s_state != RT_FAILED) fail(T("Der KI-Anbieter hat keine Antwort geliefert.", "The AI provider gave no answer.", "El proveedor de IA no ha respondido.", "Le fournisseur d’IA n’a pas répondu.", "Il fornitore di IA non ha risposto.")); break; }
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
        if (s_warm_req) { s_warm_req = false; warm_up(); }
        if (!s_active) continue;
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
    s_own = config_provider() == PROV_OWN;
    uint8_t *store = heap_caps_malloc(UP_BUF_BYTES + 1, MALLOC_CAP_SPIRAM);
    StaticStreamBuffer_t *sb = heap_caps_malloc(sizeof(StaticStreamBuffer_t), MALLOC_CAP_INTERNAL);
    s_up = xStreamBufferCreateStatic(UP_BUF_BYTES, FRAME * 2, store, sb);
    s_rec = heap_caps_malloc(REC_MAX * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    xTaskCreatePinnedToCore(chain_task, "kette", 12288, NULL, 5, &s_task, tskNO_AFFINITY);
}

bool chain_start(const char *skill, const char *name)
{
    if (s_active) return true;
    if (!s_rec || !s_up) return false;
    memory_new_talk();
    snprintf(s_skill, sizeof(s_skill), "%s", skill ? skill : "");
    snprintf(s_skill_name, sizeof(s_skill_name), "%s", name ? name : "");
    s_stop = false;
    s_user_end = false;
    s_widget = false;
    s_last_answer[0] = 0;
    s_active = true;
    usage_session_begin();
    xTaskNotifyGive(s_task);
    return true;
}

void chain_warm(void)
{
    if (!s_task) return;
    s_warm_req = true;
    xTaskNotifyGive(s_task);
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
