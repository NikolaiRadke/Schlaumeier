// Websuche: Die Realtime-API kann selbst nicht suchen. Deshalb fragt das
// Werkzeug "suche" die Responses-API mit eingebauter Websuche und gibt das
// Ergebnis an das Gespraech zurueck.
#include "esp_attr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "config.h"
#include "models.h"
#include "api.h"
#include "usage.h"
#include "search.h"
#include "lang.h"

static const char *search_instructions(void)
{
    static char buf[900];
    snprintf(buf, sizeof(buf), "Search the web and answer in %s in at most two short sentences that can be read aloud. "
             "Facts only, no introduction, no links in the text. "
             "Exception: if the request asks for a table, a ranking or one line per entry, give every requested line completely, "
             "short and without sentences, one line each, at most 20 lines.%s", lang_name_en(),
             g_cfg.kinder ? " The answer is for a child: keep it child-friendly, leave out violent or sexual details and use only reputable sources." : "");
    if (lang() == LANG_DE)
        snprintf(buf, sizeof(buf), "Suche im Netz und antworte auf Deutsch in höchstens zwei kurzen Sätzen, "
               "die man vorlesen kann. Nur die Fakten, keine Einleitung, keine Links im Text. "
               "Ausnahme: Verlangt die Anfrage eine Tabelle, eine Rangliste oder je Eintrag eine Zeile, gib alle verlangten Zeilen vollständig an, "
               "kurz und ohne Sätze, jede in einer eigenen Zeile, höchstens 20 Zeilen.%s",
               g_cfg.kinder ? " Die Antwort ist für ein Kind: kindgerecht, ohne Einzelheiten zu Gewalt oder Sexuellem, nur aus seriösen Quellen." : "");
    return buf;
}

// Auftrag eines Skills: Das Ergebnis geht ohne Umweg ueber die Sprach-KI aufs Display
static const char *table_instructions(void)
{
    static EXT_RAM_BSS_ATTR char buf[1900];
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    int n = snprintf(buf, sizeof(buf), M(
        "Heute ist der %02d.%02d.%04d. Führe den Auftrag mit der Websuche aus und gib nur die fertige Tabelle zurück. "
        "Erste Zeile: \"Titel: \" und höchstens 18 Zeichen. Danach je Eintrag eine Zeile, Spalten mit | getrennt, genau wie im Muster des Auftrags. "
        "Ganz unten eine Zeile \"Sagen: \" mit ein bis zwei kurzen Sätzen zum Vorlesen: das Wichtigste aus der Tabelle mit den echten Namen und Zahlen, "
        "vor allem zur Zeile mit > und zu den Zeilen nach dem Strich. Datum und Ergebnisse so, wie man sie spricht. "
        "Die Werte im Muster sind erfunden, übernimm keinen davon. "
        "Keine Einleitung, kein Kommentar, keine Quellen oder Links, kein Markdown. "
        "Prüf vor der Antwort, ob alle verlangten Zeilen da und vollständig sind, und such sonst weiter. Erfinde nichts. "
        "Fehlt im Auftrag eine nötige Angabe oder findest du nichts, antworte stattdessen mit einem kurzen Satz.",
        "Today is %02d.%02d.%04d (day.month.year). Carry out the task using web search and return only the finished table. "
        "First line: \"Title: \" and at most 18 characters. Then one line per entry, columns separated by |, exactly as in the pattern of the task. "
        "At the very bottom one line \"Say: \" with one or two short sentences to be read aloud: the essentials of the table with the real names and numbers, "
        "above all the row with > and the rows after the divider. Dates and results the way people say them. "
        "The values in the pattern are invented, don't use any of them. "
        "No introduction, no comment, no sources or links, no Markdown. "
        "Before answering, check that all requested lines are there and complete, otherwise keep searching. Make nothing up. "
        "If the task lacks something you need or you find nothing, answer with one short sentence instead."),
        t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    if (lang() != LANG_DE && n < (int)sizeof(buf)) snprintf(buf + n, sizeof(buf) - n, " Write in %s.", lang_name_en());
    return buf;
}

static const char *TAG = "suche";

#define BODY_MAX (96 * 1024)

static char *post_json(const char *url, const char *key, const char *body, int timeout_ms, int *status)
{
    char auth[230];
    snprintf(auth, sizeof(auth), "Bearer %s", key);
    esp_http_client_config_t c = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = timeout_ms,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    esp_http_client_set_header(h, "Authorization", auth);
    esp_http_client_set_header(h, "Content-Type", "application/json");
    char *resp = NULL;
    int len = strlen(body);
    if (esp_http_client_open(h, len) == ESP_OK && esp_http_client_write(h, body, len) == len) {
        esp_http_client_fetch_headers(h);
        *status = esp_http_client_get_status_code(h);
        resp = heap_caps_malloc(BODY_MAX, MALLOC_CAP_SPIRAM);
        int got = 0, r;
        while (resp && (r = esp_http_client_read(h, resp + got, BODY_MAX - 1 - got)) > 0) {
            got += r;
            if (got >= BODY_MAX - 1) break;
        }
        if (resp) resp[got] = 0;
    } else {
        ESP_LOGW(TAG, "Verbindung fehlgeschlagen");
    }
    esp_http_client_cleanup(h);
    return resp;
}

// Mistral: Conversations-API mit eingebauter Websuche
static bool search_mistral(const char *query, bool table, char *answer, int answer_len, char *source, int source_len)
{
    cJSON *req = cJSON_CreateObject();
    char model[MODEL_NAME_LEN];
    model_name(MODEL_MISTRAL_CHAT, model);
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddStringToObject(req, "instructions",
        table ? table_instructions() : search_instructions());
    if (table) {
        cJSON_AddStringToObject(req, "inputs", query);
    } else {
        char q[400];
        snprintf(q, sizeof(q), M("%s (Ort: %s)", "%s (location: %s)"), query, g_cfg.ort_name);
        cJSON_AddStringToObject(req, "inputs", q);
    }
    cJSON_AddBoolToObject(req, "store", false);
    cJSON *tools = cJSON_AddArrayToObject(req, "tools");
    cJSON *ws = cJSON_CreateObject();
    cJSON_AddStringToObject(ws, "type", "web_search");
    cJSON_AddItemToArray(tools, ws);
    api_out(API_MISTRAL_SEARCH, req);
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) return false;
    ESP_LOGI(TAG, "Suche (Mistral): %s", query);
    char url[256];
    api_url(API_MISTRAL_SEARCH, model, url, sizeof(url));
    int status = 0;
    char *resp = post_json(url, g_cfg.mistral_key, body, table ? 60000 : 25000, &status);
    free(body);
    if (!resp) { snprintf(answer, answer_len, "%s", M("Suche nicht erreichbar", "search unreachable")); return false; }
    cJSON *j = cJSON_Parse(resp);
    if (status != 200 || !j) {
        ESP_LOGW(TAG, "HTTP %d: %.300s", status, resp);
        if (status >= 400 && status != 401 && status != 429) models_refresh();
        free(resp);
        cJSON_Delete(j);
        snprintf(answer, answer_len, M("Suche fehlgeschlagen (HTTP %d)", "search failed (HTTP %d)"), status);
        return false;
    }
    free(resp);
    api_in(API_MISTRAL_SEARCH, j);
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(j, "outputs")) {
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(item, "type");
        if (!cJSON_IsString(type) || strcmp(type->valuestring, "message.output")) continue;
        const cJSON *content = cJSON_GetObjectItemCaseSensitive(item, "content");
        if (cJSON_IsString(content)) {
            int n = strlen(answer);
            snprintf(answer + n, answer_len - n, "%s", content->valuestring);
            continue;
        }
        const cJSON *part;
        cJSON_ArrayForEach(part, content) {
            const cJSON *pt = cJSON_GetObjectItemCaseSensitive(part, "type");
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(part, "text");
            if (cJSON_IsString(pt) && !strcmp(pt->valuestring, "text") && cJSON_IsString(t)) {
                int n = strlen(answer);
                snprintf(answer + n, answer_len - n, "%s", t->valuestring);
            } else if (cJSON_IsString(pt) && !strcmp(pt->valuestring, "tool_reference") && !source[0]) {
                const cJSON *title = cJSON_GetObjectItemCaseSensitive(part, "title");
                const cJSON *url = cJSON_GetObjectItemCaseSensitive(part, "url");
                if (cJSON_IsString(title)) snprintf(source, source_len, "%s", title->valuestring);
                else if (cJSON_IsString(url)) snprintf(source, source_len, "%s", url->valuestring);
            }
        }
    }
    // Kosten: Tokens zu den Preisen des Textmodells (die Gebuehr je Suche ist nicht enthalten)
    const cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "usage");
    const cJSON *in = cJSON_GetObjectItemCaseSensitive(u, "prompt_tokens");
    const cJSON *out = cJSON_GetObjectItemCaseSensitive(u, "completion_tokens");
    model_price_t p = model_price(MODEL_MISTRAL_CHAT);
    float cost = ((cJSON_IsNumber(in) ? in->valuedouble : 0) * p.text_in + (cJSON_IsNumber(out) ? out->valuedouble : 0) * p.text_out) / 1e6f;
    usage_add_cost(cost);
    ESP_LOGI(TAG, "Ergebnis (%.4f $): %s [%s]", cost, answer, source);
    cJSON_Delete(j);
    return answer[0] != 0;
}

static bool search(const char *query, bool table, char *answer, int answer_len, char *source, int source_len)
{
    answer[0] = 0;
    source[0] = 0;
    if (!query || !query[0]) {
        snprintf(answer, answer_len, "%s", M("keine Suchanfrage", "no search query"));
        return false;
    }
    if (config_provider() == PROV_MISTRAL || (config_provider() == PROV_OWN && !g_cfg.openai_key[0])) return search_mistral(query, table, answer, answer_len, source, source_len);
    if (!g_cfg.openai_key[0]) { snprintf(answer, answer_len, "%s", M("Websuche braucht einen OpenAI-Key", "web search needs an OpenAI key")); return false; }

    cJSON *req = cJSON_CreateObject();
    char model[MODEL_NAME_LEN];
    model_name(MODEL_OPENAI_SEARCH, model);
    cJSON_AddStringToObject(req, "model", model);
    cJSON_AddStringToObject(req, "instructions",
        table ? table_instructions() : search_instructions());
    cJSON_AddStringToObject(req, "input", query);
    cJSON_AddNumberToObject(req, "max_output_tokens", table ? 5000 : 1500);
    cJSON *tools = cJSON_AddArrayToObject(req, "tools");
    cJSON *ws = cJSON_CreateObject();
    cJSON_AddStringToObject(ws, "type", "web_search");
    cJSON_AddStringToObject(ws, "search_context_size", table ? "medium" : "low");
    cJSON *loc = cJSON_AddObjectToObject(ws, "user_location");
    cJSON_AddStringToObject(loc, "type", "approximate");
    cJSON_AddStringToObject(loc, "country", "DE");
    cJSON_AddStringToObject(loc, "city", g_cfg.ort_name);
    cJSON_AddItemToArray(tools, ws);
    api_out(API_OPENAI_SEARCH, req);
    char *body = cJSON_PrintUnformatted(req);
    cJSON_Delete(req);
    if (!body) return false;

    ESP_LOGI(TAG, "Suche: %s", query);
    char url[256];
    api_url(API_OPENAI_SEARCH, model, url, sizeof(url));
    int status = 0;
    char *resp = post_json(url, g_cfg.openai_key, body, table ? 60000 : 25000, &status);
    free(body);
    if (!resp) {
        snprintf(answer, answer_len, "%s", M("Suche nicht erreichbar", "search unreachable"));
        return false;
    }

    cJSON *j = cJSON_Parse(resp);
    free(resp);
    if (!j) {
        snprintf(answer, answer_len, "%s", M("Antwort der Suche unlesbar", "search answer unreadable"));
        return false;
    }
    if (status != 200) {
        const cJSON *err = cJSON_GetObjectItemCaseSensitive(j, "error");
        const cJSON *msg = err ? cJSON_GetObjectItemCaseSensitive(err, "message") : NULL;
        ESP_LOGW(TAG, "HTTP %d: %s", status, cJSON_IsString(msg) ? msg->valuestring : "?");
        if (status >= 400 && status != 401 && status != 429) models_refresh();
        snprintf(answer, answer_len, M("Suche fehlgeschlagen (HTTP %d)", "search failed (HTTP %d)"), status);
        cJSON_Delete(j);
        return false;
    }

    // Text und erste Quelle aus output[] -> message -> content[] -> output_text
    api_in(API_OPENAI_SEARCH, j);
    int searches = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(j, "output")) {
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(item, "type");
        if (!cJSON_IsString(type)) continue;
        if (!strcmp(type->valuestring, "web_search_call")) { searches++; continue; }
        if (strcmp(type->valuestring, "message")) continue;
        const cJSON *part;
        cJSON_ArrayForEach(part, cJSON_GetObjectItemCaseSensitive(item, "content")) {
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(part, "text");
            if (cJSON_IsString(t)) {
                int n = strlen(answer);
                snprintf(answer + n, answer_len - n, "%s", t->valuestring);
            }
            const cJSON *ann;
            cJSON_ArrayForEach(ann, cJSON_GetObjectItemCaseSensitive(part, "annotations")) {
                const cJSON *title = cJSON_GetObjectItemCaseSensitive(ann, "title");
                const cJSON *url = cJSON_GetObjectItemCaseSensitive(ann, "url");
                if (!source[0] && cJSON_IsString(url))
                    snprintf(source, source_len, "%s", cJSON_IsString(title) ? title->valuestring : url->valuestring);
            }
        }
    }

    const cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "usage");
    const cJSON *in = u ? cJSON_GetObjectItemCaseSensitive(u, "input_tokens") : NULL;
    const cJSON *out = u ? cJSON_GetObjectItemCaseSensitive(u, "output_tokens") : NULL;
    model_price_t p = model_price(MODEL_OPENAI_SEARCH);
    float cost = (searches ? searches : 1) * p.per_search +
                 ((cJSON_IsNumber(in) ? in->valuedouble : 0) * p.text_in +
                  (cJSON_IsNumber(out) ? out->valuedouble : 0) * p.text_out) / 1e6f;
    usage_add_cost(cost);
    ESP_LOGI(TAG, "Ergebnis (%.4f $): %s [%s]", cost, answer, source);
    cJSON_Delete(j);
    return answer[0] != 0;
}

bool search_web(const char *query, char *answer, int answer_len, char *source, int source_len)
{
    return search(query, false, answer, answer_len, source, source_len);
}

bool search_table(const char *order, char *answer, int answer_len)
{
    char source[160];
    return search(order, true, answer, answer_len, source, sizeof(source));
}
