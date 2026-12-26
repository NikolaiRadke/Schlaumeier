// Sprach-Sitzung ueber WebSocket: OpenAI Realtime oder Google Gemini Live
// (ANBIETER in schlaumeier.txt). Mistral laeuft als Kette in chain.c.
//
// OpenAI Realtime API ueber WebSocket.
// Ablauf: verbinden -> session.update (Anweisungen, Werkzeuge, Audioformat)
// -> Verlauf einspielen -> Mikrofon streamen. Der Server erkennt per VAD das
// Ende einer Frage und antwortet mit Audio (PCM 24 kHz), das hier auf 16 kHz
// umgerechnet und abgespielt wird.
#include "esp_attr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_crt_bundle.h"
#include "esp_websocket_client.h"
#include "mbedtls/base64.h"
#include "cJSON.h"
#include "api.h"
#include "config.h"
#include "models.h"
#include "audio.h"
#include "wake.h"
#include "usage.h"
#include "memory.h"
#include "tools.h"
#include "shortcut.h"
#include "mp3.h"
#include "ui.h"
#include "realtime.h"
#include "lang.h"
#include "chain.h"
#include "skills.h"

static const char *TAG = "realtime";

#define FOLLOWUP_MS      8000      // Fenster fuer Rueckfragen ohne Wake Word
#define FIRST_SPEECH_MS  9000      // so lange warten wir nach dem Wake Word auf die Frage
#define MAX_SESSION_MS   180000    // harte Grenze pro Sitzung
#define UPLOAD_CHUNK     1600      // 100 ms bei 16 kHz
#define UPLOAD_BUF_BYTES (16000 * 2 * 8)   // 8 s Vorlauf, solange die Verbindung aufgebaut wird

typedef enum { MSG_WS_TEXT, MSG_CONNECTED, MSG_DISCONNECTED, MSG_STOP, MSG_TOOL_DONE } msg_kind_t;
typedef struct { msg_kind_t kind; char *data; } msg_t;

static rt_state_cb_t s_cb;
static QueueHandle_t s_q;
static StreamBufferHandle_t s_up;
static esp_websocket_client_handle_t s_ws;
static volatile bool s_active = false;
static volatile bool s_ready = false;        // session.update ist raus
static rt_state_t s_state = RT_ENDED;
static volatile int s_http_status = 0;   // Statuscode des Verbindungsaufbaus

// Zustand der laufenden Sitzung
static int64_t s_t_start, s_t_idle;          // Start, Beginn des Wartens
static bool s_heard_speech;                  // mindestens eine Frage gehoert
static bool s_tool_pending;                  // Werkzeug aufgerufen: nach response.done Antwort anfordern
static int s_tools_running;                  // Werkzeuge, die noch arbeiten (z. B. Websuche)
static bool s_resp_done_seen;                // response.done kam, waehrend ein Werkzeug noch lief
static bool s_resp_active;                   // eine Antwort laeuft gerade (response.create gesendet)
static bool s_recreate;                      // laufende Antwort abgebrochen: danach neu anfordern
static uint32_t s_gen;                       // Sitzungsnummer: Ergebnisse alter Sitzungen verwerfen
static QueueHandle_t s_tool_q;

// Werkzeuge laufen in einer eigenen Task. Eine Websuche dauert 10 bis 20 s;
// liefe sie im Worker, wuerde in der Zeit nichts empfangen und abgespielt,
// die Ansage stockt und die Verbindung kann abreissen.
typedef struct {
    uint32_t gen;
    char *name, *call_id, *args;
    char *result;
    bool end, widget;
} tool_job_t;
static char s_skill[SKILL_ID_MAX + 1], s_skill_name[64];   // faengt von selbst mit diesem Skill an, leer = wartet auf eine Frage
static bool s_end_after_response;            // z. B. nach "ruhe" oder Tageslimit
static bool s_widget_this_turn;
static bool s_audio_started;
static bool s_followup_announced;
static bool s_answered;                      // mindestens eine Antwort gegeben
static bool s_user_speaking;                 // VAD meldet Sprache
static int64_t s_t_asked, s_t_heard;         // Ende der Frage, Abschrift da (0 = schon gemeldet)
static bool s_awaiting_tr;                   // warte auf Abschrift, bevor geantwortet wird
static int64_t s_tr_deadline;
static volatile bool s_user_end;             // per Taste oder "Danke" beendet
static EXT_RAM_BSS_ATTR char s_last_answer[1500];   // PSRAM

// Gemini Live
static bool s_gemini;                        // Anbieter dieser Sitzung
static bool s_gm_turn;                       // Antwort-Runde laeuft (Audio oder Werkzeug kam)
static int64_t s_gm_last_in;                 // letzte Abschrift der Frage
static EXT_RAM_BSS_ATTR char s_gm_in[600];   // Abschrift der Frage (kommt in Stuecken)
static EXT_RAM_BSS_ATTR char s_gm_out[1500]; // Abschrift der Antwort
static char s_close_reason[96];              // Grund beim Schliessen durch den Server

// Zusammensetzen grosser WebSocket-Nachrichten
static char *s_rx;
static int s_rx_len, s_rx_cap;

static void set_state(rt_state_t s, const char *info)
{
    s_state = s;
    if (s_cb) s_cb(s, info);
}

static void ws_send_json(cJSON *o)
{
    char *txt = cJSON_PrintUnformatted(o);
    if (txt && s_ws && esp_websocket_client_is_connected(s_ws))
        esp_websocket_client_send_text(s_ws, txt, strlen(txt), pdMS_TO_TICKS(3000));
    free(txt);
}

// Nachricht an OpenAI nach dem Verbindungsaufbau
static void ws_send_event(cJSON *o)
{
    api_event_out(API_OPENAI_VOICE, o);
    ws_send_json(o);
}

static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *d = data;
    msg_t m = {0};
    switch (id) {
        case WEBSOCKET_EVENT_CONNECTED:
            m.kind = MSG_CONNECTED;
            xQueueSend(s_q, &m, 0);
            break;
        case WEBSOCKET_EVENT_ERROR:
            if (d && d->error_handle.esp_ws_handshake_status_code)
                s_http_status = d->error_handle.esp_ws_handshake_status_code;
            /* fall through */
        case WEBSOCKET_EVENT_DISCONNECTED:
        case WEBSOCKET_EVENT_CLOSED:
            m.kind = MSG_DISCONNECTED;
            xQueueSend(s_q, &m, 0);
            break;
        case WEBSOCKET_EVENT_DATA:
            if (d->op_code == 0x8 && d->data_len > 2) {           // Close mit Begruendung
                int n = d->data_len - 2;
                if (n > (int)sizeof(s_close_reason) - 1) n = sizeof(s_close_reason) - 1;
                memcpy(s_close_reason, d->data_ptr + 2, n);
                s_close_reason[n] = 0;
                break;
            }
            // Text; Gemini schickt sein JSON in Binaer-Rahmen
            if (d->op_code != 0x1 && d->op_code != 0x0 && d->op_code != 0x2) break;
            if (d->payload_offset == 0 && d->op_code != 0x0) s_rx_len = 0;
            if (s_rx_len + d->data_len + 1 > s_rx_cap) {
                int cap = s_rx_len + d->data_len + 1 + 16384;
                char *n = heap_caps_realloc(s_rx, cap, MALLOC_CAP_SPIRAM);
                if (!n) { s_rx_len = 0; break; }
                s_rx = n;
                s_rx_cap = cap;
            }
            memcpy(s_rx + s_rx_len, d->data_ptr, d->data_len);
            s_rx_len += d->data_len;
            if (d->fin && d->payload_offset + d->data_len >= d->payload_len) {
                s_rx[s_rx_len] = 0;
                m.kind = MSG_WS_TEXT;
                m.data = heap_caps_malloc(s_rx_len + 1, MALLOC_CAP_SPIRAM);
                if (m.data) {
                    memcpy(m.data, s_rx, s_rx_len + 1);
                    if (xQueueSend(s_q, &m, pdMS_TO_TICKS(500)) != pdTRUE) free(m.data);
                }
                s_rx_len = 0;
            }
            break;
        default:
            break;
    }
}

static void send_session_update(void)
{
    cJSON *ev = cJSON_CreateObject();
    cJSON_AddStringToObject(ev, "type", "session.update");
    cJSON *s = cJSON_AddObjectToObject(ev, "session");
    cJSON_AddStringToObject(s, "type", "realtime");
    char model[MODEL_NAME_LEN];
    model_name(MODEL_OPENAI_VOICE, model);
    cJSON_AddStringToObject(s, "model", model);
    char *instr = memory_build_instructions(true);
    cJSON_AddStringToObject(s, "instructions", instr ? instr : "");
    free(instr);
    cJSON *mods = cJSON_AddArrayToObject(s, "output_modalities");
    cJSON_AddItemToArray(mods, cJSON_CreateString("audio"));
    cJSON_AddNumberToObject(s, "max_output_tokens", 1200);   // schuetzt vor Monologen

    cJSON *audio = cJSON_AddObjectToObject(s, "audio");
    cJSON *in = cJSON_AddObjectToObject(audio, "input");
    cJSON *fmt = cJSON_AddObjectToObject(in, "format");
    cJSON_AddStringToObject(fmt, "type", "audio/pcm");
    cJSON_AddNumberToObject(fmt, "rate", 24000);
    cJSON *td = cJSON_AddObjectToObject(in, "turn_detection");
    cJSON_AddStringToObject(td, "type", "server_vad");
    cJSON_AddNumberToObject(td, "threshold", 0.5);   // Geraeusche filtert die Abschrift-Pruefung
    cJSON_AddNumberToObject(td, "prefix_padding_ms", 300);
    cJSON_AddNumberToObject(td, "silence_duration_ms", 650);
    // Antwort erst, wenn die Abschrift geprueft ist (Geraeusche, "Aeh", "Danke")
    cJSON_AddBoolToObject(td, "create_response", false);
    cJSON_AddBoolToObject(td, "interrupt_response", false);
    cJSON *tr = cJSON_AddObjectToObject(in, "transcription");
    model_name(MODEL_OPENAI_STT, model);
    cJSON_AddStringToObject(tr, "model", model);
    cJSON_AddStringToObject(tr, "language", lang_code());
    char (*hints)[64] = heap_caps_calloc(SHORTCUT_HINTS, 64, MALLOC_CAP_SPIRAM);
    if (hints) {
        cJSON *kw = cJSON_AddArrayToObject(tr, "keywords");
        int n = shortcut_hints(hints, SHORTCUT_HINTS);
        for (int i = 0; i < n; i++) cJSON_AddItemToArray(kw, cJSON_CreateString(hints[i]));
        // Einzelne kurze Woerter versteht die Abschrift sonst leicht falsch ("Lauter" wurde zu "Ja")
        cJSON_AddItemToArray(kw, cJSON_CreateString(T("lauter", "louder", "más alto", "plus fort", "più forte")));
        cJSON_AddItemToArray(kw, cJSON_CreateString(T("leiser", "quieter", "más bajo", "moins fort", "più piano")));
        free(hints);
    }
    cJSON *nr = cJSON_AddObjectToObject(in, "noise_reduction");
    cJSON_AddStringToObject(nr, "type", "near_field");
    cJSON *out = cJSON_AddObjectToObject(audio, "output");
    cJSON *ofmt = cJSON_AddObjectToObject(out, "format");
    cJSON_AddStringToObject(ofmt, "type", "audio/pcm");
    cJSON_AddNumberToObject(ofmt, "rate", 24000);
    cJSON_AddStringToObject(out, "voice", g_cfg.stimme);

    cJSON *tools = tools_definitions();
    if (tools) cJSON_AddItemToObject(s, "tools", tools);
    cJSON_AddStringToObject(s, "tool_choice", "auto");
    api_out(API_OPENAI_VOICE, ev);
    ws_send_json(ev);
    cJSON_Delete(ev);

    // Verlauf der letzten Wortwechsel
    cJSON *hist = cJSON_CreateArray();
    memory_history_events(hist);
    cJSON *it;
    cJSON_ArrayForEach(it, hist) ws_send_event(it);
    cJSON_Delete(hist);
}

// Rahmen um die Tondaten, beim Start der Sitzung aus der Anbieter-Datei geholt
static EXT_RAM_BSS_ATTR char s_head[API_HEAD_LEN], s_tail[API_TAIL_LEN];

static int wrap_audio(char *msg, const unsigned char *b64, size_t len)
{
    size_t h = strlen(s_head), t = strlen(s_tail);
    memcpy(msg, s_head, h);
    memcpy(msg + h, b64, len);
    memcpy(msg + h + len, s_tail, t + 1);
    return h + len + t;
}

static void upload_audio(void)
{
    // Die grossen Puffer liegen im PSRAM. Im internen RAM fehlte ihr Platz sonst fuer den Stack
    // der Websocket-Task, und keine Frage kam mehr durch ("Error create websocket task").
    static int16_t pcm[UPLOAD_CHUNK];
    static EXT_RAM_BSS_ATTR int16_t pcm24[UPLOAD_CHUNK * 3 / 2 + 4];
    static EXT_RAM_BSS_ATTR unsigned char b64[(UPLOAD_CHUNK * 3 / 2 + 4) * 2 * 4 / 3 + 8];
    // Hoechstens 3 Stuecke pro Durchlauf, damit der Worker auch empfangene
    // Nachrichten abarbeitet. Klappt ein Senden nicht, sofort aufhoeren statt
    // den ganzen Puffer gegen eine blockierte Verbindung zu druecken.
    int budget = 3;
    while (budget-- > 0 && xStreamBufferBytesAvailable(s_up) >= sizeof(pcm)) {
        xStreamBufferReceive(s_up, pcm, sizeof(pcm), 0);
        int n24 = audio_resample_16_to_24(pcm, UPLOAD_CHUNK, pcm24, sizeof(pcm24) / 2);
        size_t olen = 0;
        mbedtls_base64_encode(b64, sizeof(b64), &olen, (const unsigned char *)pcm24, n24 * 2);
        // JSON von Hand bauen: spart Speicher und Zeit
        static EXT_RAM_BSS_ATTR char msg[API_HEAD_LEN + sizeof(b64) + API_TAIL_LEN];
        if (esp_websocket_client_send_text(s_ws, msg, wrap_audio(msg, b64, olen), pdMS_TO_TICKS(200)) < 0) break;
    }
}

static void play_delta(const char *b64)
{
    size_t in_len = strlen(b64), olen = 0;
    size_t cap = in_len * 3 / 4 + 4;
    uint8_t *pcm = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!pcm) return;
    if (mbedtls_base64_decode(pcm, cap, &olen, (const unsigned char *)b64, in_len) == 0 && olen >= 2)
        audio_play_24k((const int16_t *)pcm, olen / 2);
    free(pcm);
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static void send_response_create(void)
{
    s_tool_pending = false;
    s_resp_done_seen = false;
    s_audio_started = false;
    s_resp_active = true;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "response.create");
    ws_send_event(o);
    cJSON_Delete(o);
}

// Neue Frage angenommen: Antwort anfordern. Laeuft schon eine (der Nutzer hat in
// zwei Stuecken gesprochen, z. B. "Zeig mir ein Bild." ... "Otter."), wird sie
// abgebrochen und danach neu angefordert, damit sie beide Teile kennt.
static void request_response(void)
{
    if (!s_resp_active) { send_response_create(); return; }
    if (s_tool_pending) return;    // Antwort nach dem Werkzeug kommt ohnehin und sieht die neue Frage
    ESP_LOGI(TAG, "Frage ergaenzt: laufende Antwort abbrechen und neu anfordern");
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "response.cancel");
    ws_send_event(o);
    cJSON_Delete(o);
    audio_stop();
    s_audio_started = false;
    s_recreate = true;
}

static void free_job(tool_job_t *j)
{
    if (!j) return;
    free(j->name); free(j->call_id); free(j->args); free(j->result);
    free(j);
}

static void tool_task(void *arg)
{
    for (;;) {
        tool_job_t *j;
        if (xQueueReceive(s_tool_q, &j, portMAX_DELAY) != pdTRUE) continue;
        if (j->gen == s_gen && s_active) j->result = tools_execute(j->name, j->args, &j->end, &j->widget);
        msg_t m = { .kind = MSG_TOOL_DONE, .data = (char *)j };
        if (xQueueSend(s_q, &m, pdMS_TO_TICKS(2000)) != pdTRUE) free_job(j);
    }
}

static void handle_function_call(const cJSON *ev)
{
    const char *name = jstr(ev, "name"), *call_id = jstr(ev, "call_id"), *args = jstr(ev, "arguments");
    if (!name || !call_id) return;
    tool_job_t *j = calloc(1, sizeof(*j));
    if (!j) return;
    j->gen = s_gen;
    j->name = strdup(name);
    j->call_id = strdup(call_id);
    j->args = strdup(args ? args : "{}");
    s_tool_pending = true;
    s_tools_running++;
    if (xQueueSend(s_tool_q, &j, 0) != pdTRUE) { s_tools_running--; free_job(j); }
}

static void give_up(void);

// Alle Werkzeuge fertig: Antwort anfordern. Spielt gleich ein MP3, ist das schon die Antwort.
static void after_tools(void)
{
    if (shortcut_pending()) { s_user_end = true; s_active = false; return; }
    if (tools_no_question()) { give_up(); return; }
    const char *note = mp3_wanted();
    if (!note) { send_response_create(); return; }
    memory_add('A', note);
    usage_save();
    s_end_after_response = true;
    s_answered = true;
    set_state(RT_FOLLOWUP, NULL);
}

// Werkzeug fertig (im Worker): Ergebnis schicken, ggf. Antwort anfordern
static void tool_done(tool_job_t *j)
{
    if (j->gen != s_gen || !s_active) { free_job(j); return; }
    if (j->end) s_end_after_response = true;
    if (j->widget) s_widget_this_turn = true;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "conversation.item.create");
    cJSON *item = cJSON_AddObjectToObject(o, "item");
    cJSON_AddStringToObject(item, "type", "function_call_output");
    cJSON_AddStringToObject(item, "call_id", j->call_id);
    cJSON_AddStringToObject(item, "output", j->result ? j->result : "{}");
    ws_send_event(o);
    cJSON_Delete(o);
    free_job(j);
    if (s_tools_running > 0) s_tools_running--;
    if (s_tools_running == 0 && s_resp_done_seen) after_tools();
}

// ---- Abschrift pruefen -------------------------------------------------------
static bool all_words_in(const char *norm, const char *const *set)
{
    char buf[200];
    snprintf(buf, sizeof(buf), "%s", norm);
    char *save = NULL;
    int words = 0;
    for (char *w = strtok_r(buf, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        words++;
        bool hit = false;
        for (int i = 0; set[i]; i++) if (!strcmp(w, set[i])) { hit = true; break; }
        if (!hit) return false;
    }
    return words > 0;
}

typedef enum { TR_ACCEPT, TR_IGNORE, TR_GOODBYE } tr_verdict_t;

static tr_verdict_t judge_transcript(const char *t)
{
    // Fuellwoerter und Verabschiedungen je Sprache (kleingeschrieben, Apostroph = Leerzeichen)
    static const char *const FILLER_DE[] = { "äh", "ähm", "ähh", "äähm", "öh", "öhm", "ah", "aah", "ahh", "oh", "ohh",
        "eh", "hm", "hmm", "hmmm", "mhm", "mmh", "mm", "aha", "uh", "uhm", "um", "ach", "na", "huch", "ups",
        "oha", "hä", "ha", "haha", "ja", "jo", "ne", "so", NULL };
    static const char *const BYE_DE[] = { "danke", "dankeschön", "vielen", "dank", "schön", "tschüss", "tschüs",
        "ciao", "okay", "ok", "gut", "super", "alles", "klar", "das", "wars", "war", "es", "reicht", "ende",
        "stopp", "stop", "fertig", "prima", "toll", "cool", "s", "wars", "nein", "bis", "bald", "dann", NULL };
    static const char *const FILLER_EN[] = { "uh", "uhh", "um", "umm", "uhm", "er", "erm", "eh", "ah", "aah", "oh", "ohh",
        "hm", "hmm", "hmmm", "mm", "mmm", "mhm", "huh", "ha", "haha", "oops", "well", "so", NULL };
    static const char *const BYE_EN[] = { "thanks", "thank", "you", "very", "much", "bye", "goodbye", "good", "ok", "okay",
        "great", "that", "s", "it", "all", "enough", "stop", "done", "fine", "cool", "no", "see", "later", "cheers",
        "perfect", "nice", "alright", "right", "night", NULL };
    static const char *const FILLER_ES[] = { "eh", "ehm", "em", "emm", "ah", "aah", "oh", "uh", "hm", "hmm", "mm", "mmm",
        "este", "pues", "ay", "uy", "ja", "jaja", NULL };
    static const char *const BYE_ES[] = { "gracias", "muchas", "mil", "adiós", "adios", "chao", "chau", "hasta", "luego",
        "pronto", "vale", "ok", "okay", "bueno", "bien", "perfecto", "genial", "eso", "es", "todo", "ya", "está", "esta",
        "basta", "listo", "no", "nada", "más", "mas", "fin", "buenas", "noches", NULL };
    static const char *const FILLER_FR[] = { "euh", "euhh", "heu", "hum", "hm", "hmm", "mm", "mmm", "ah", "oh", "eh",
        "ben", "bah", "beh", "ouf", "ha", "haha", NULL };
    static const char *const BYE_FR[] = { "merci", "beaucoup", "au", "revoir", "salut", "ciao", "à", "a", "plus",
        "bientôt", "bientot", "ok", "okay", "d", "accord", "c", "est", "tout", "ça", "ca", "suffit", "bon", "bien",
        "super", "parfait", "génial", "genial", "non", "fini", "stop", "bonne", "journée", "soirée", "nuit", "rien",
        "voilà", "voila", NULL };
    static const char *const FILLER_IT[] = { "ehm", "eh", "ehh", "em", "mm", "mmm", "hm", "hmm", "ah", "oh", "uh",
        "beh", "boh", "cioè", "allora", "insomma", "ah", "ha", "haha", NULL };
    static const char *const BYE_IT[] = { "grazie", "mille", "tante", "ciao", "arrivederci", "a", "presto", "dopo",
        "ok", "okay", "va", "bene", "basta", "così", "cosi", "perfetto", "ottimo", "fatto", "è", "e", "tutto", "no",
        "niente", "buonanotte", "buona", "giornata", "serata", "fine", "stop", "d", "accordo", NULL };
    static const char *const *const FILLERS[LANG_COUNT] = { FILLER_DE, FILLER_EN, FILLER_ES, FILLER_FR, FILLER_IT };
    static const char *const *const BYES[LANG_COUNT] = { BYE_DE, BYE_EN, BYE_ES, BYE_FR, BYE_IT };
    const char *const *FILLER = FILLERS[lang()];
    const char *const *BYE = BYES[lang()];
    if (!t) return TR_IGNORE;
    char norm[200];
    text_normalize(t, norm, sizeof(norm));
    int letters = 0;
    for (const char *p = norm; *p; p++) if (*p != ' ') letters++;
    if (letters < 3) return TR_IGNORE;
    // typische Phantasie-Abschriften bei reinem Rauschen
    static const char *const PHANTOM[] = { "untertitel", "zuschauen", "amara", "copyright", "subtitles", "watching",
        "sous titres", "abonnez", "sottotitoli", "iscriviti", "subtítulos", "subtitulos", "suscríbete", NULL };
    for (int i = 0; PHANTOM[i]; i++) if (strstr(norm, PHANTOM[i])) return TR_IGNORE;
    if (all_words_in(norm, FILLER)) return TR_IGNORE;
    if (all_words_in(norm, BYE)) return TR_GOODBYE;
    return TR_ACCEPT;
}

int rt_judge_transcript(const char *t)
{
    tr_verdict_t v = judge_transcript(t);
    return v == TR_ACCEPT ? 0 : v == TR_IGNORE ? 1 : 2;
}

// Keine Frage erkannt (Stille, Geraeusch, Fuellwort): kurzer Ton, Gespraech zu Ende
static void give_up(void)
{
    audio_tone(TONE_CLOSE);
    s_awaiting_tr = false;
    s_active = false;
}

// Kurzbefehl ("Einkaufsliste"): Gespraech zu, das Hauptprogramm zeigt es dann an
static bool take_shortcut(const char *t)
{
    shortcut_t sc = shortcut_match(t);
    if (!sc) return false;
    ESP_LOGI(TAG, "Kurzbefehl: %s", t);
    shortcut_set(sc);
    s_awaiting_tr = false;
    s_user_end = true;
    s_active = false;
    return true;
}

static void delete_item(const char *item_id)
{
    if (!item_id) return;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "conversation.item.delete");
    cJSON_AddStringToObject(o, "item_id", item_id);
    ws_send_event(o);
    cJSON_Delete(o);
}

static void handle_transcript(const cJSON *ev, bool failed)
{
    if (!s_awaiting_tr) return;   // zu spaet, schon verworfen
    const char *t = failed ? NULL : jstr(ev, "transcript");
    if (take_shortcut(t)) return;
    tr_verdict_t v = judge_transcript(t);
    if (v == TR_ACCEPT) {
        s_awaiting_tr = false;
        ESP_LOGI(TAG, "Du: %s", t);
        memory_add('U', t);
        usage_count_question();
        if (usage_limit_reached()) s_end_after_response = true;
        s_widget_this_turn = false;
        s_audio_started = false;
        set_state(RT_THINKING, NULL);
        request_response();
        return;
    }
    delete_item(jstr(ev, "item_id"));
    if (v == TR_GOODBYE) {
        ESP_LOGI(TAG, "Verabschiedung: %s", t);
        audio_tone(TONE_BYE);
        s_awaiting_tr = false;
        s_user_end = true;
        s_active = false;          // Gespraech beenden
        return;
    }
    ESP_LOGI(TAG, "keine Frage erkannt: %s", t ? t : "(keine Abschrift)");
    give_up();
}

static void handle_event(const char *txt)
{
    cJSON *ev = cJSON_Parse(txt);
    if (!ev) return;
    api_in(API_OPENAI_VOICE, ev);
    const char *type = jstr(ev, "type");
    if (!type) { cJSON_Delete(ev); return; }

    if (!strcmp(type, "response.output_audio.delta")) {
        const char *delta = jstr(ev, "delta");
        if (delta && !s_recreate) {      // Reste einer abgebrochenen Antwort nicht abspielen
            if (!s_audio_started) {
                s_audio_started = true;
                audio_play_reset_resampler();
                set_state(RT_SPEAKING, NULL);
                if (s_t_asked && s_t_heard)
                    ESP_LOGI(TAG, "Wartezeit nach der Frage: Abschrift %d ms, dann erster Ton %d ms",
                             (int)((s_t_heard - s_t_asked) / 1000), (int)((esp_timer_get_time() - s_t_heard) / 1000));
                s_t_asked = s_t_heard = 0;
            }
            play_delta(delta);
        }
    } else if (!strcmp(type, "session.created") || !strcmp(type, "session.updated")) {
        ESP_LOGI(TAG, "%s", type);
    } else if (!strcmp(type, "input_audio_buffer.speech_started")) {
        s_heard_speech = true;
        s_user_speaking = true;
        // Bei der ersten Frage Gesicht "hoert zu"; bei Rueckfragen erst, wenn
        // die Abschrift taugt (sonst flackert die Anzeige bei jedem Geraeusch)
        if (!s_answered) set_state(RT_LISTENING, LISTEN_TXT);
    } else if (!strcmp(type, "input_audio_buffer.speech_stopped")) {
        s_user_speaking = false;
        s_awaiting_tr = true;
        s_t_asked = esp_timer_get_time();
        s_t_heard = 0;
        s_tr_deadline = s_t_asked + 5000000;
    } else if (!strcmp(type, "conversation.item.input_audio_transcription.completed")) {
        s_t_heard = esp_timer_get_time();
        const cJSON *sec = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(ev, "usage"), "seconds");
        if (cJSON_IsNumber(sec)) usage_add_cost(sec->valuedouble / 60 * model_price(MODEL_OPENAI_STT).per_minute);
        handle_transcript(ev, false);
    } else if (!strcmp(type, "conversation.item.input_audio_transcription.failed")) {
        handle_transcript(ev, true);
    } else if (!strcmp(type, "response.output_audio_transcript.done")) {
        const char *t = jstr(ev, "transcript");
        if (t && s_recreate) {
            ESP_LOGI(TAG, "abgebrochen: %s", t);
        } else if (t) {
            ESP_LOGI(TAG, "Schlaumeier: %s", t);
            memory_add('A', t);
            // Ansage vor einem Werkzeug ("Ich schau mal nach") nicht anzeigen:
            // dort steht dann "Ich schaue nach…", gleich kommt die echte Antwort
            if (!s_tool_pending) {
                snprintf(s_last_answer, sizeof(s_last_answer), "%s", t);
                if (!s_widget_this_turn) ui_answer(t, false);
            }
        }
    } else if (!strcmp(type, "response.function_call_arguments.done")) {
        handle_function_call(ev);
    } else if (!strcmp(type, "response.done")) {
        const cJSON *resp = cJSON_GetObjectItemCaseSensitive(ev, "response");
        usage_add_response(cJSON_GetObjectItemCaseSensitive(resp, "usage"));
        const char *status = jstr(resp, "status");
        if (status && !strcmp(status, "failed")) {
            ESP_LOGW(TAG, "Antwort fehlgeschlagen");
        }
        s_resp_active = false;
        if (s_recreate) {
            s_recreate = false;
            // Abgebrochene Antwort: neu anfordern (ausser ein Werkzeug kam noch
            // dazwischen, dann fordert dessen Ende die Antwort an)
            if (!s_tool_pending) { send_response_create(); cJSON_Delete(ev); return; }
        }
        if (s_tool_pending) {
            // Antwort auf die Werkzeugergebnisse anfordern, sobald alle fertig sind
            if (s_tools_running == 0) after_tools();
            else s_resp_done_seen = true;
        } else {
            usage_save();
            s_answered = true;
            if (!g_cfg.rueckfrage) s_end_after_response = true;   // ohne Rueckfragen: Ende nach der Antwort
            s_t_idle = esp_timer_get_time();
            s_followup_announced = false;
            set_state(RT_FOLLOWUP, NULL);
        }
    } else if (!strcmp(type, "error")) {
        const cJSON *err = cJSON_GetObjectItemCaseSensitive(ev, "error");
        const char *msg = jstr(err, "message");
        ESP_LOGE(TAG, "Fehler: %s", msg ? msg : txt);
        const char *code = jstr(err, "code");
        if (code && (strstr(code, "unknown_param") || strstr(code, "missing_required") || strstr(code, "invalid_value") || strstr(code, "invalid_type")))
            models_refresh();         // Felder umbenannt? Vielleicht steht es schon in der Anbieter-Datei
        // Harmlose Fehler (z. B. leerer Puffer) ignorieren, echte beenden die Sitzung
        if (code && (strstr(code, "invalid_api_key") || strstr(code, "insufficient_quota") || strstr(code, "model_not_found"))) {
            static char why[160];
            if (strstr(code, "model_not_found")) {
                model_gone(why, sizeof(why));
                msg = why;
            }
            set_state(RT_FAILED, msg);
            s_active = false;
        }
    }
    cJSON_Delete(ev);
}


// ============================================================================
// Google Gemini Live (BidiGenerateContent)
// Unterschiede zu OpenAI: Mikrofon in 16 kHz, Antwort-Audio 24 kHz in
// serverContent.modelTurn; der Server erkennt das Ende der Frage und antwortet
// selbst (kein response.create). Die Abschrift der Frage wird geprueft, sobald
// die Antwort beginnt: "Danke"/"Tschuess" beendet, reine Geraeusche werden
// verworfen.
// ============================================================================

// JSON-Schema (OpenAI-Stil) in das Gemini-Schema umschreiben: Typen gross,
// leere Objekte ohne "properties"
static void gm_fix_schema(cJSON *sch)
{
    if (!cJSON_IsObject(sch)) return;
    cJSON *t = cJSON_GetObjectItemCaseSensitive(sch, "type");
    if (cJSON_IsString(t)) {
        char up[16];
        int i = 0;
        for (; t->valuestring[i] && i < 15; i++) up[i] = (t->valuestring[i] >= 'a' && t->valuestring[i] <= 'z') ? t->valuestring[i] - 32 : t->valuestring[i];
        up[i] = 0;
        cJSON_ReplaceItemInObject(sch, "type", cJSON_CreateString(up));
    }
    cJSON *props = cJSON_GetObjectItemCaseSensitive(sch, "properties");
    if (props) {
        if (!props->child) cJSON_DeleteItemFromObject(sch, "properties");
        else { cJSON *p; cJSON_ArrayForEach(p, props) gm_fix_schema(p); }
    }
    cJSON *items = cJSON_GetObjectItemCaseSensitive(sch, "items");
    if (items) gm_fix_schema(items);
}

static void gm_send_setup(void)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *s = cJSON_AddObjectToObject(root, "setup");
    char name[MODEL_NAME_LEN], model[64];
    model_name(MODEL_GEMINI_VOICE, name);
    snprintf(model, sizeof(model), "models/%s", name);
    cJSON_AddStringToObject(s, "model", model);
    cJSON *gc = cJSON_AddObjectToObject(s, "generationConfig");
    cJSON *mods = cJSON_AddArrayToObject(gc, "responseModalities");
    cJSON_AddItemToArray(mods, cJSON_CreateString("AUDIO"));
    cJSON *sc = cJSON_AddObjectToObject(gc, "speechConfig");
    cJSON *vc = cJSON_AddObjectToObject(sc, "voiceConfig");
    cJSON *pv = cJSON_AddObjectToObject(vc, "prebuiltVoiceConfig");
    cJSON_AddStringToObject(pv, "voiceName", g_cfg.gemini_stimme);

    // Anweisungen plus bisheriger Verlauf (Gemini bekommt ihn als Text)
    char *instr = memory_build_instructions(true);
    char *hist = memory_history_text();
    size_t cap = (instr ? strlen(instr) : 0) + (hist ? strlen(hist) : 0) + 4;
    char *all = malloc(cap);
    if (all) snprintf(all, cap, "%s\n%s", instr ? instr : "", hist ? hist : "");
    free(instr);
    free(hist);
    cJSON *si = cJSON_AddObjectToObject(s, "systemInstruction");
    cJSON *parts = cJSON_AddArrayToObject(si, "parts");
    cJSON *part = cJSON_CreateObject();
    cJSON_AddStringToObject(part, "text", all ? all : "");
    cJSON_AddItemToArray(parts, part);
    free(all);

    cJSON *tools = cJSON_AddArrayToObject(s, "tools");
    cJSON *defs = tools_definitions();
    if (defs) {
        cJSON *fd = cJSON_CreateObject();
        cJSON *arr = cJSON_AddArrayToObject(fd, "functionDeclarations");
        cJSON *it;
        cJSON_ArrayForEach(it, defs) {
            cJSON *f = cJSON_CreateObject();
            cJSON *n = cJSON_GetObjectItemCaseSensitive(it, "name"), *d = cJSON_GetObjectItemCaseSensitive(it, "description");
            if (!cJSON_IsString(n)) { cJSON_Delete(f); continue; }
            cJSON_AddStringToObject(f, "name", n->valuestring);
            if (cJSON_IsString(d)) cJSON_AddStringToObject(f, "description", d->valuestring);
            cJSON *p = cJSON_GetObjectItemCaseSensitive(it, "parameters");
            if (p) {
                cJSON *pp = cJSON_Duplicate(p, true);
                gm_fix_schema(pp);
                if (cJSON_GetObjectItemCaseSensitive(pp, "properties")) cJSON_AddItemToObject(f, "parameters", pp);
                else cJSON_Delete(pp);   // Werkzeug ohne Parameter
            }
            cJSON_AddItemToArray(arr, f);
        }
        cJSON_AddItemToArray(tools, fd);
        cJSON_Delete(defs);
    }
    if (strcasecmp(config_search_mode(), "aus")) {
        cJSON *gs = cJSON_CreateObject();
        cJSON_AddObjectToObject(gs, "googleSearch");
        cJSON_AddItemToArray(tools, gs);
    }

    cJSON *ric = cJSON_AddObjectToObject(s, "realtimeInputConfig");
    cJSON *aad = cJSON_AddObjectToObject(ric, "automaticActivityDetection");
    cJSON_AddNumberToObject(aad, "prefixPaddingMs", 300);
    cJSON_AddNumberToObject(aad, "silenceDurationMs", 700);
    cJSON *itc = cJSON_AddObjectToObject(s, "inputAudioTranscription");
    cJSON *lc = cJSON_AddArrayToObject(itc, "languageCodes");
    cJSON_AddItemToArray(lc, cJSON_CreateString(lang_bcp47()));
    cJSON_AddObjectToObject(s, "outputAudioTranscription");
    api_out(API_GEMINI_VOICE, root);
    ws_send_json(root);
    cJSON_Delete(root);
}

static void gm_upload_audio(void)
{
    static EXT_RAM_BSS_ATTR int16_t pcm[UPLOAD_CHUNK];
    static EXT_RAM_BSS_ATTR unsigned char b64[UPLOAD_CHUNK * 2 * 4 / 3 + 8];
    static EXT_RAM_BSS_ATTR char msg[API_HEAD_LEN + sizeof(b64) + API_TAIL_LEN];
    int budget = 3;
    while (budget-- > 0 && xStreamBufferBytesAvailable(s_up) >= sizeof(pcm)) {
        xStreamBufferReceive(s_up, pcm, sizeof(pcm), 0);
        size_t olen = 0;
        mbedtls_base64_encode(b64, sizeof(b64), &olen, (const unsigned char *)pcm, sizeof(pcm));
        if (esp_websocket_client_send_text(s_ws, msg, wrap_audio(msg, b64, olen), pdMS_TO_TICKS(200)) < 0) break;
    }
}

static void append(char *dst, size_t cap, const char *add)
{
    size_t n = strlen(dst);
    if (add && n < cap - 1) snprintf(dst + n, cap - n, "%s", add);
}

// Die Antwort beginnt (erstes Audio oder Werkzeug): Frage pruefen
static void gm_begin_turn(void)
{
    s_gm_turn = true;
    s_gm_out[0] = 0;
    s_widget_this_turn = false;
    s_audio_started = false;
    if (take_shortcut(s_gm_in)) return;
    tr_verdict_t v = s_gm_in[0] ? judge_transcript(s_gm_in) : TR_ACCEPT;   // Abschrift kann nachkommen
    if (v == TR_GOODBYE) {
        ESP_LOGI(TAG, "Verabschiedung: %s", s_gm_in);
        audio_tone(TONE_BYE);
        s_user_end = true;
        s_active = false;
        return;
    }
    if (v == TR_IGNORE) {
        ESP_LOGI(TAG, "keine Frage erkannt: %s", s_gm_in);
        give_up();
        return;
    }
    ESP_LOGI(TAG, "Du: %s", s_gm_in[0] ? s_gm_in : "(Abschrift fehlt)");
    if (s_gm_in[0]) memory_add('U', s_gm_in);
    usage_count_question();
    if (usage_limit_reached()) s_end_after_response = true;
    s_gm_in[0] = 0;
    set_state(RT_THINKING, NULL);
}

static void gm_end_turn(void)
{
    s_gm_turn = false;
    if (s_gm_out[0]) {
        ESP_LOGI(TAG, "Schlaumeier: %s", s_gm_out);
        memory_add('A', s_gm_out);
        snprintf(s_last_answer, sizeof(s_last_answer), "%s", s_gm_out);
        if (!s_widget_this_turn) ui_answer(s_gm_out, false);
    }
    usage_save();
    s_answered = true;
    if (!g_cfg.rueckfrage) s_end_after_response = true;
    s_t_idle = esp_timer_get_time();
    s_followup_announced = false;
    set_state(RT_FOLLOWUP, NULL);
}

// Kosten aus usageMetadata
static void gm_usage(const cJSON *u)
{
    float cost = 0;
    model_price_t p = model_price(MODEL_GEMINI_VOICE);
    int total = 0;
    static const char *const LISTS[] = { "promptTokensDetails", "responseTokensDetails", "toolUsePromptTokensDetails" };
    for (int l = 0; l < 3; l++) {
        const cJSON *arr = cJSON_GetObjectItemCaseSensitive(u, LISTS[l]), *it;
        cJSON_ArrayForEach(it, arr) {
            const char *mod = jstr(it, "modality");
            const cJSON *tc = cJSON_GetObjectItemCaseSensitive(it, "tokenCount");
            if (!mod || !cJSON_IsNumber(tc)) continue;
            bool audio = !strcmp(mod, "AUDIO");
            float price = l == 1 ? (audio ? p.audio_out : p.text_out) : (audio ? p.audio_in : p.text_in);
            cost += tc->valueint * price / 1e6f;
            total += tc->valueint;
        }
    }
    const cJSON *th = cJSON_GetObjectItemCaseSensitive(u, "thoughtsTokenCount");
    if (cJSON_IsNumber(th)) { cost += th->valueint * p.text_out / 1e6f; total += th->valueint; }
    if (cost > 0) {
        usage_add_cost(cost);
        usage_add_tokens(total);
        ESP_LOGI(TAG, "Gemini-Kosten: %.4f $ (%d Tokens)", cost, total);
    }
}

static void begin_skill(void);

static void gm_handle(const char *txt)
{
    cJSON *ev = cJSON_Parse(txt);
    if (!ev) return;
    api_in(API_GEMINI_VOICE, ev);
    const cJSON *sc = cJSON_GetObjectItemCaseSensitive(ev, "serverContent");
    const cJSON *tc = cJSON_GetObjectItemCaseSensitive(ev, "toolCall");
    const cJSON *um = cJSON_GetObjectItemCaseSensitive(ev, "usageMetadata");
    if (cJSON_GetObjectItemCaseSensitive(ev, "setupComplete")) {
        ESP_LOGI(TAG, "Gemini bereit");
        s_ready = true;
        if (s_skill[0]) begin_skill();
    }
    if (sc) {
        const cJSON *it = cJSON_GetObjectItemCaseSensitive(sc, "inputTranscription");
        const char *t = jstr(it, "text");
        if (t && t[0] && !s_gm_turn) {
            append(s_gm_in, sizeof(s_gm_in), t);
            s_heard_speech = true;
            s_gm_last_in = esp_timer_get_time();
            if (s_state != RT_LISTENING) set_state(RT_LISTENING, LISTEN_TXT);
        }
        const cJSON *mt = cJSON_GetObjectItemCaseSensitive(sc, "modelTurn");
        const cJSON *parts = cJSON_GetObjectItemCaseSensitive(mt, "parts"), *p;
        cJSON_ArrayForEach(p, parts) {
            const cJSON *inl = cJSON_GetObjectItemCaseSensitive(p, "inlineData");
            const char *data = jstr(inl, "data");
            if (!data) continue;
            if (!s_gm_turn) gm_begin_turn();
            if (!s_active) continue;
            if (!s_audio_started) {
                s_audio_started = true;
                audio_play_reset_resampler();
                set_state(RT_SPEAKING, NULL);
            }
            play_delta(data);
        }
        const cJSON *ot = cJSON_GetObjectItemCaseSensitive(sc, "outputTranscription");
        const char *o = jstr(ot, "text");
        if (o && s_gm_turn) append(s_gm_out, sizeof(s_gm_out), o);
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sc, "interrupted"))) audio_stop();
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sc, "turnComplete")) && s_gm_turn && s_tools_running == 0)
            gm_end_turn();
    }
    if (tc) {
        if (!s_gm_turn) gm_begin_turn();
        const cJSON *calls = cJSON_GetObjectItemCaseSensitive(tc, "functionCalls"), *c;
        cJSON_ArrayForEach(c, calls) {
            if (!s_active) break;
            const char *name = jstr(c, "name"), *id = jstr(c, "id");
            if (!name) continue;
            tool_job_t *j = calloc(1, sizeof(*j));
            if (!j) continue;
            j->gen = s_gen;
            j->name = strdup(name);
            j->call_id = strdup(id ? id : "");
            const cJSON *args = cJSON_GetObjectItemCaseSensitive(c, "args");
            j->args = args ? cJSON_PrintUnformatted(args) : strdup("{}");
            s_gm_out[0] = 0;   // Ansage vor dem Werkzeug nicht anzeigen
            s_tools_running++;
            ESP_LOGI(TAG, "Werkzeug: %s", name);
            if (xQueueSend(s_tool_q, &j, 0) != pdTRUE) { s_tools_running--; free_job(j); }
        }
    }
    if (um) gm_usage(um);
    if (cJSON_GetObjectItemCaseSensitive(ev, "goAway")) ESP_LOGW(TAG, "Gemini beendet die Verbindung bald");
    cJSON_Delete(ev);
}

static void gm_tool_done(tool_job_t *j)
{
    if (j->gen != s_gen || !s_active) { free_job(j); return; }
    if (j->end) s_end_after_response = true;
    if (j->widget) s_widget_this_turn = true;
    if (shortcut_pending()) { free_job(j); s_user_end = true; s_active = false; return; }
    if (tools_no_question()) { free_job(j); give_up(); return; }
    if (mp3_wanted()) {            // gleich spielt das MP3: keine Antwort mehr holen
        free_job(j);
        if (s_tools_running > 0) s_tools_running--;
        if (s_tools_running) return;
        s_gm_out[0] = 0;
        memory_add('A', mp3_wanted());
        gm_end_turn();
        return;
    }
    cJSON *root = cJSON_CreateObject();
    cJSON *tr = cJSON_AddObjectToObject(root, "toolResponse");
    cJSON *arr = cJSON_AddArrayToObject(tr, "functionResponses");
    cJSON *fr = cJSON_CreateObject();
    cJSON_AddStringToObject(fr, "id", j->call_id);
    cJSON_AddStringToObject(fr, "name", j->name);
    cJSON *res = j->result ? cJSON_Parse(j->result) : NULL;
    if (!cJSON_IsObject(res)) {
        cJSON_Delete(res);
        res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "ergebnis", j->result ? j->result : "");
    }
    cJSON_AddItemToObject(fr, "response", res);
    cJSON_AddItemToArray(arr, fr);
    ws_send_json(root);
    cJSON_Delete(root);
    free_job(j);
    if (s_tools_running > 0) s_tools_running--;
}

// Statt einer Frage: das Modell soll mit dem Skill anfangen
static void begin_skill(void)
{
    char txt[400], said[80];
    snprintf(txt, sizeof(txt), M(
        "Es ist Zeit für den Skill \"%s\". Rufe jetzt sofort skill mit dem Namen %s auf, ohne vorher etwas zu sagen, und folge dann seinen Anweisungen. "
        "Du meldest dich von selbst, niemand hat gefragt.",
        "It is time for the skill \"%s\". Call skill with the name %s right now without saying anything first, then follow its instructions. "
        "You are speaking up on your own, nobody asked."), s_skill_name, s_skill);
    snprintf(said, sizeof(said), "Skill %s", s_skill_name);
    memory_add('U', said);
    s_heard_speech = true;
    cJSON *o = cJSON_CreateObject();
    if (s_gemini) {
        cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "realtimeInput"), "text", txt);
        ws_send_json(o);
        s_gm_last_in = esp_timer_get_time();       // gezaehlt wird, sobald Gemini antwortet
    } else {
        cJSON_AddStringToObject(o, "type", "conversation.item.create");
        cJSON *item = cJSON_AddObjectToObject(o, "item");
        cJSON_AddStringToObject(item, "type", "message");
        cJSON_AddStringToObject(item, "role", "user");
        cJSON *part = cJSON_CreateObject();
        cJSON_AddStringToObject(part, "type", "input_text");
        cJSON_AddStringToObject(part, "text", txt);
        cJSON_AddItemToArray(cJSON_AddArrayToObject(item, "content"), part);
        ws_send_event(o);
        usage_count_question();
        if (usage_limit_reached()) s_end_after_response = true;
        send_response_create();
    }
    cJSON_Delete(o);
    set_state(RT_THINKING, NULL);
}

static void close_ws(void)
{
    wake_set_streaming(false);
    if (s_ws) {
        if (esp_websocket_client_is_connected(s_ws))
            esp_websocket_client_close(s_ws, pdMS_TO_TICKS(300));   // die Server schliessen ohnehin nicht
        esp_websocket_client_destroy(s_ws);   // stoppt den Client-Task bei Bedarf selbst
        s_ws = NULL;
    }
    s_ready = false;
}

static void worker(void *arg)
{
    for (;;) {
        msg_t m;
        if (xQueueReceive(s_q, &m, pdMS_TO_TICKS(20)) == pdTRUE) {
            switch (m.kind) {
                case MSG_CONNECTED:
                    ESP_LOGI(TAG, "verbunden nach %d ms", (int)((esp_timer_get_time() - s_t_start) / 1000));
                    if (s_gemini) {
                        gm_send_setup();          // bereit erst nach setupComplete
                    } else {
                        send_session_update();
                        s_ready = true;
                        if (s_skill[0]) begin_skill();
                    }
                    break;
                case MSG_WS_TEXT:
                    if (s_active) { if (s_gemini) gm_handle(m.data); else handle_event(m.data); }
                    free(m.data);
                    break;
                case MSG_DISCONNECTED:
                    if (s_active) {
                        ESP_LOGW(TAG, "Verbindung getrennt (HTTP %d) %s", s_http_status, s_close_reason);
                        s_active = false;
                        static char why[160];
                        const char *pn = config_provider_name();
                        snprintf(why, sizeof(why), T("Keine Verbindung zu %s.", "No connection to %s.", "Sin conexión con %s.", "Pas de connexion à %s.", "Nessuna connessione a %s."), pn);
                        bool key_bad = s_http_status == 401 || s_http_status == 403 ||
                                       strcasestr(s_close_reason, "api key") || strcasestr(s_close_reason, "permission");
                        if (key_bad) snprintf(why, sizeof(why), T("%s lehnt den API-Key ab. Bitte in der Konfiguration prüfen.", "%s rejects the API key. Please check the settings.", "%s rechaza la clave API. Revisa la configuración.", "%s refuse la clé API. Vérifie la configuration.", "%s rifiuta la chiave API. Controlla le impostazioni."), pn);
                        else if (s_http_status == 429 || strcasestr(s_close_reason, "quota"))
                            snprintf(why, sizeof(why), T("%s meldet: Guthaben oder Limit erschöpft.", "%s says: credit or limit used up.", "%s dice: saldo o límite agotado.", "%s signale : crédit ou limite épuisé.", "%s segnala: credito o limite esaurito."), pn);
                        else if (model_error(s_http_status, s_close_reason)) model_gone(why, sizeof(why));
                        else if (s_close_reason[0])
                            snprintf(why, sizeof(why), "%s: %s", pn, s_close_reason);
                        // Vielleicht hat der Anbieter etwas umgestellt und die Dateien im Repo wissen es schon
                        if (!key_bad && (s_http_status >= 400 || s_close_reason[0])) models_refresh();
                        if (s_heard_speech && !s_http_status && !s_close_reason[0]) set_state(RT_ENDED, NULL);
                        else set_state(RT_FAILED, why);
                    }
                    break;
                case MSG_STOP:
                    s_active = false;
                    break;
                case MSG_TOOL_DONE:
                    if (s_gemini) gm_tool_done((tool_job_t *)m.data);
                    else tool_done((tool_job_t *)m.data);
                    break;
            }
        }
        if (s_ws && !s_active) {
            close_ws();
            if (s_state != RT_FAILED) set_state(RT_ENDED, NULL);
            xStreamBufferReset(s_up);
            continue;
        }
        if (!s_active) continue;

        // Mikrofon nur hochladen, wenn jemand sprechen soll: nicht, waehrend
        // die Antwort entsteht oder der Lautsprecher laeuft (Half-Duplex).
        if (s_ready && s_gemini) {
            // Gemini erkennt das Ende der Frage selbst und braucht dafuer die Stille
            // danach: hochladen, bis die Antwort beginnt
            if (s_gm_turn || (s_skill[0] && !s_answered) || s_end_after_response || s_state == RT_SPEAKING || audio_is_playing()) xStreamBufferReset(s_up);
            else gm_upload_audio();
        } else if (s_ready) {
            bool responding = (s_state == RT_THINKING || s_state == RT_SPEAKING || s_awaiting_tr);
            if (responding || s_end_after_response || audio_is_playing()) xStreamBufferReset(s_up);
            else upload_audio();
        }

        int64_t now = esp_timer_get_time();
        if (s_gemini && !s_gm_turn && (s_state == RT_LISTENING || s_state == RT_THINKING)) {
            if (s_state == RT_LISTENING && s_gm_in[0] && now - s_gm_last_in > 800000)
                set_state(RT_THINKING, NULL);          // Frage fertig, Antwort kommt
            if (now - s_gm_last_in > 8000000) {
                // Gemini hat nicht geantwortet (z. B. nur Geraeusch)
                ESP_LOGI(TAG, "keine Antwort von Gemini");
                give_up();
                continue;
            }
        }
        if (now - s_t_start > (int64_t)MAX_SESSION_MS * 1000) {
            ESP_LOGI(TAG, "Sitzung zu lang, Ende");
            s_active = false;
            continue;
        }
        if (!s_heard_speech && now - s_t_start > (int64_t)FIRST_SPEECH_MS * 1000) {
            ESP_LOGI(TAG, "keine Frage gehoert");
            give_up();
            continue;
        }
        if (s_awaiting_tr && now > s_tr_deadline) {
            ESP_LOGI(TAG, "keine Abschrift");
            give_up();
            continue;
        }
        if (s_state == RT_FOLLOWUP) {
            // Steht das Ende fest, zaehlt nicht mehr, ob noch jemand etwas sagt
            if (audio_is_playing() || (!s_end_after_response &&
                (s_user_speaking || s_awaiting_tr || (s_gemini && now - s_gm_last_in < 1500000)))) {
                s_t_idle = now;   // Fenster startet erst nach dem Sprechen
            } else if (s_end_after_response) {
                s_active = false;
            } else {
                if (!s_followup_announced) {
                    s_followup_announced = true;
                    audio_tone(TONE_WAKE);              // gleicher Ton wie nach dem Wake Word: jetzt sprechen
                    s_t_idle = esp_timer_get_time() + 300000;   // Fenster startet nach dem Ton
                    set_state(RT_FOLLOWUP, "bereit");   // Anzeige "Rueckfrage moeglich"
                }
                if (now - s_t_idle > (int64_t)FOLLOWUP_MS * 1000) {
                    audio_tone(TONE_CLOSE);             // Fenster zu: ab jetzt wieder das Wake Word
                    s_active = false;
                }
            }
        }
    }
}

static bool s_chain;      // Mistral oder eigener Anbieter: alles laeuft ueber chain.c

void rt_init(rt_state_cb_t cb)
{
    s_chain = config_provider() == PROV_MISTRAL || config_provider() == PROV_OWN;
    if (s_chain) { chain_init(cb); return; }   // spart die Tasks der WebSocket-Sitzung
    s_cb = cb;
    s_q = xQueueCreate(32, sizeof(msg_t));
    // transport_ws schreibt bei Fehlern den ganzen Verbindungs-Header ins Log,
    // samt API-Key. Darum ganz stumm; websocket_client meldet den Fehler trotzdem.
    esp_log_level_set("transport_ws", ESP_LOG_NONE);
    uint8_t *store = heap_caps_malloc(UPLOAD_BUF_BYTES + 1, MALLOC_CAP_SPIRAM);
    StaticStreamBuffer_t *sb = heap_caps_malloc(sizeof(StaticStreamBuffer_t), MALLOC_CAP_INTERNAL);
    s_up = xStreamBufferCreateStatic(UPLOAD_BUF_BYTES, 1, store, sb);
    s_tool_q = xQueueCreate(4, sizeof(tool_job_t *));
    xTaskCreatePinnedToCore(worker, "rt_worker", 8192, NULL, 5, NULL, 0);
    xTaskCreatePinnedToCore(tool_task, "rt_tools", 8192, NULL, 4, NULL, tskNO_AFFINITY);
}

static bool start(const char *skill, const char *name)
{
    if (s_chain) return chain_start(skill, name);
    if (s_active) return true;
    memory_new_talk();
    snprintf(s_skill, sizeof(s_skill), "%s", skill ? skill : "");
    snprintf(s_skill_name, sizeof(s_skill_name), "%s", name ? name : "");
    char uri[256], headers[300], model[MODEL_NAME_LEN];
    s_gemini = config_provider() == PROV_GEMINI;
    if (s_gemini) {
        model_name(MODEL_GEMINI_VOICE, model);
        api_url(API_GEMINI_VOICE, model, uri, sizeof(uri));
        snprintf(headers, sizeof(headers), "x-goog-api-key: %s\r\n", g_cfg.gemini_key);
    } else {
        model_name(MODEL_OPENAI_VOICE, model);
        api_url(API_OPENAI_VOICE, model, uri, sizeof(uri));
        snprintf(headers, sizeof(headers), "Authorization: Bearer %s\r\n", g_cfg.openai_key);
    }
    api_audio(s_gemini ? API_GEMINI_VOICE : API_OPENAI_VOICE, s_head, s_tail);
    esp_websocket_client_config_t c = {
        .uri = uri,
        .headers = headers,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .task_stack = 6144,
        .task_prio = 6,
        .network_timeout_ms = 10000,
        .disable_auto_reconnect = true,
        .ping_interval_sec = 20,
    };
    // Erst lokal anlegen: Der Worker raeumt jeden s_ws ab, solange s_active
    // noch false ist. Wuerde s_ws schon hier gesetzt, zerstoert er den Client,
    // bevor er gestartet ist ("Client was not started").
    ESP_LOGI(TAG, "freier interner Speicher: %u (groesster Block %u)",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    esp_websocket_client_handle_t h = esp_websocket_client_init(&c);
    if (!h) return false;
    esp_websocket_register_events(h, WEBSOCKET_EVENT_ANY, ws_event, NULL);
    xStreamBufferReset(s_up);
    s_t_start = esp_timer_get_time();
    s_heard_speech = false;
    s_tool_pending = false;
    s_tools_running = 0;
    s_resp_done_seen = false;
    s_resp_active = false;
    s_recreate = false;
    s_gen++;
    tools_session_begin();
    shortcut_set(SC_NONE);
    s_end_after_response = false;
    s_widget_this_turn = false;
    s_audio_started = false;
    s_last_answer[0] = 0;
    s_ready = false;
    s_http_status = 0;
    s_followup_announced = false;
    s_answered = false;
    s_user_end = false;
    s_user_speaking = false;
    s_awaiting_tr = false;
    s_t_asked = s_t_heard = 0;
    s_gm_turn = false;
    s_gm_in[0] = 0;
    s_gm_out[0] = 0;
    s_gm_last_in = 0;
    s_close_reason[0] = 0;
    s_active = true;
    s_ws = h;
    usage_session_begin();
    set_state(RT_CONNECTING, NULL);
    wake_set_streaming(true);   // Mikrofon puffert schon, waehrend die Verbindung entsteht
    if (esp_websocket_client_start(h) != ESP_OK) {
        s_active = false;
        return false;
    }
    return true;
}

bool rt_start(void) { return start(NULL, NULL); }
bool rt_start_skill(const char *id, const char *name) { return start(id, name); }

void rt_warm(void) { if (s_chain) chain_warm(); }

bool rt_user_ended(void) { return s_chain ? chain_user_ended() : s_user_end; }

void rt_stop(void)
{
    if (s_chain) { chain_stop(); return; }
    s_user_end = true;
    msg_t m = { .kind = MSG_STOP };
    xQueueSend(s_q, &m, 0);
}

bool rt_active(void) { return s_chain ? chain_active() : (s_active || s_ws != NULL); }

const char *rt_last_answer(void) { return s_chain ? chain_last_answer() : s_last_answer; }
bool rt_widget_this_turn(void) { return s_chain ? chain_widget_this_turn() : s_widget_this_turn; }

void rt_push_audio(const int16_t *pcm, int samples)
{
    if (s_chain) { chain_push_audio(pcm, samples); return; }
    if (!s_active) return;
    if (xStreamBufferSpacesAvailable(s_up) < (size_t)samples * 2) return;   // Puffer voll: verwerfen
    xStreamBufferSend(s_up, pcm, samples * 2, 0);
}
