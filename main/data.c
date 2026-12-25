#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "data.h"

#define DEPTH_MAX 16

// ---- Adresse ------------------------------------------------------------------------
// Vergleicht den Namen eines Platzhalters, p zeigt hinter "{"
static bool is_name(const char *p, size_t n, const char *de, const char *en)
{
    return (n == strlen(de) && !strncasecmp(p, de, n)) || (n == strlen(en) && !strncasecmp(p, en, n));
}

static bool is_value(const char *p, size_t n) { return is_name(p, n, "wert", "value"); }

bool data_needs_value(const char *tpl)
{
    for (const char *p = strchr(tpl, '{'); p; p = strchr(p + 1, '{'))
        if (is_value(p + 1, strcspn(p + 1, "}"))) return true;
    return false;
}

bool data_url(const char *tpl, const char *value, time_t now, char *out, size_t cap)
{
    if (strncasecmp(tpl, "http://", 7) && strncasecmp(tpl, "https://", 8)) return false;
    size_t n = 0;
    for (const char *p = tpl; *p; p++) {
        char add[DATA_URL_MAX] = "";
        if (*p != '{') {
            if ((unsigned char)*p <= ' ') return false;
            add[0] = *p;
        } else {
            const char *name = p + 1;
            size_t len = strcspn(name, "}"), base = strcspn(name, "+-}");
            if (!name[len]) return false;
            struct tm t;
            localtime_r(&now, &t);
            if (base < len) {                       // {datum+7}: so viele Tage weiter
                char *e;
                long d = strtol(name + base, &e, 10);
                if (e != name + len || labs(d) > 3660) return false;
                t.tm_mday += d;
                t.tm_hour = 12;                     // Sommerzeit verschiebt den Tag nicht
                t.tm_min = t.tm_sec = 0;
                t.tm_isdst = -1;
                mktime(&t);
            }
            if (is_name(name, base, "datum", "date")) strftime(add, sizeof(add), "%Y-%m-%d", &t);
            else if (is_name(name, base, "jahr", "year")) strftime(add, sizeof(add), "%Y", &t);
            else if (is_name(name, base, "monat", "month")) strftime(add, sizeof(add), "%m", &t);
            else if (is_name(name, base, "tag", "day")) strftime(add, sizeof(add), "%d", &t);
            else if (is_value(name, len)) {
                if (!value || !value[0]) return false;
                size_t a = 0;
                for (const unsigned char *v = (const unsigned char *)value; *v; v++) {
                    if (a + 4 > sizeof(add)) return false;
                    if (isalnum(*v) || strchr("-_.~", *v)) add[a++] = *v;
                    else a += snprintf(add + a, sizeof(add) - a, "%%%02X", *v);
                }
            } else return false;
            p = name + len;
        }
        size_t l = strlen(add);
        if (n + l >= cap) return false;
        memcpy(out + n, add, l);
        n += l;
    }
    out[n] = 0;
    return true;
}

// ---- Auswahl ------------------------------------------------------------------------
static bool listed(const char *name, const char *fields)
{
    size_t n = strlen(name);
    while (*fields) {
        fields += strspn(fields, ", \t");
        size_t l = strcspn(fields, ",");
        const char *next = fields + l;
        while (l && isspace((unsigned char)fields[l - 1])) l--;
        if (l && l == n && !strncasecmp(fields, name, n)) return true;
        fields = next;
    }
    return false;
}

static void pick(cJSON *j, const char *fields, int depth)
{
    for (cJSON *c = j->child, *next; c; c = next) {
        next = c->next;
        if (c->string && listed(c->string, fields)) continue;
        if (depth < DEPTH_MAX && (cJSON_IsObject(c) || cJSON_IsArray(c))) {
            pick(c, fields, depth + 1);
            if (c->child) continue;
        }
        cJSON_Delete(cJSON_DetachItemViaPointer(j, c));
    }
}

void data_pick(cJSON *j, const char *fields)
{
    if (j && fields[strspn(fields, ", \t")]) pick(j, fields, 0);
}

#ifndef HOST_TEST
// ---- Laden --------------------------------------------------------------------------
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "lang.h"
#include "repo.h"
#include "transit.h"

static const char *TAG = "daten";
#define BODY_MAX (128 * 1024)      // PSRAM

// Die Adresse kommt nicht ins Log, sie kann einen Schluessel enthalten
static char *get(const char *url, int *status)
{
    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        .buffer_size = 4096,
        .buffer_size_tx = 1024,
        .user_agent = REPO_AGENT,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    char *body = NULL;
    *status = 0;
    if (!h) return NULL;
    for (int hop = 0; hop < 5; hop++) {
        if (esp_http_client_open(h, 0) != ESP_OK) { *status = 0; goto out; }
        esp_http_client_fetch_headers(h);
        *status = esp_http_client_get_status_code(h);
        if (*status != 301 && *status != 302 && *status != 303 && *status != 307 && *status != 308) break;
        esp_http_client_flush_response(h, NULL);
        esp_http_client_close(h);
        if (esp_http_client_set_redirection(h) != ESP_OK) goto out;
    }
    if (*status != 200) goto out;
    body = heap_caps_malloc(BODY_MAX, MALLOC_CAP_SPIRAM);
    int got = 0, r = 0;
    while (body && got < BODY_MAX - 1 && (r = esp_http_client_read(h, body + got, BODY_MAX - 1 - got)) > 0) got += r;
    if (body) body[got] = 0;
    if (r < 0) { free(body); body = NULL; }
out:
    esp_http_client_cleanup(h);
    return body;
}

void data_fetch(const char *url, const char *fields, cJSON *o)
{
    int status;
    char *body = get(url, &status), *txt = NULL;
    if (!body) {
        ESP_LOGW(TAG, "nicht geladen (HTTP %d)", status);
        cJSON_AddStringToObject(o, M("fehler", "error"), status == 404 ?
            M("Dazu gibt es dort keine Daten.", "There is no data for this.") :
            M("Die Daten sind gerade nicht erreichbar.", "The data is unavailable right now."));
        return;
    }
    size_t raw = strlen(body);
    cJSON *j = json_parse_psram(body);
    if (j) {
        data_pick(j, fields);
        txt = cJSON_PrintUnformatted(j);
        cJSON_Delete(j);
        free(body);
        if (!txt) { cJSON_AddStringToObject(o, M("fehler", "error"), M("Zu wenig Speicher.", "Out of memory.")); return; }
    } else {
        txt = body;            // CSV, reiner Text
    }
    size_t n = strlen(txt);
    ESP_LOGI(TAG, "%u Bytes geladen, %u ausgewaehlt%s", (unsigned)raw, (unsigned)n, j ? "" : " (kein JSON)");
    if (n > DATA_TEXT_MAX) {
        n = DATA_TEXT_MAX;
        while (n && (txt[n] & 0xC0) == 0x80) n--;      // kein halbes Zeichen
        txt[n] = 0;
        cJSON_AddBoolToObject(o, M("gekuerzt", "truncated"), true);
        cJSON_AddStringToObject(o, M("daten", "data"), txt);
    } else if (j) {
        cJSON_AddRawToObject(o, M("daten", "data"), txt);
    } else {
        cJSON_AddStringToObject(o, M("daten", "data"), txt);
    }
    free(txt);
}
#endif
