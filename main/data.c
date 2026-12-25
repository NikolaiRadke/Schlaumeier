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
    size_t n = 0;
    if (!strncasecmp(tpl, "webcal", 6)) {           // nur ein anderer Name fuer https://
        const char *rest = tpl + 6 + (tolower((unsigned char)tpl[6]) == 's');
        if (strncmp(rest, "://", 3) || cap < 9) return false;
        memcpy(out, "https://", 8);
        n = 8;
        tpl = rest + 3;
    } else if (strncasecmp(tpl, "http://", 7) && strncasecmp(tpl, "https://", 8)) return false;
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

// ---- Kalender -----------------------------------------------------------------------
bool data_is_ical(const char *b, size_t n)
{
    static const char K[] = "BEGIN:VCALENDAR";
    if (n >= 3 && !memcmp(b, "\xEF\xBB\xBF", 3)) { b += 3; n -= 3; }
    while (n && isspace((unsigned char)*b)) { b++; n--; }
    return n >= sizeof(K) - 1 && !strncasecmp(b, K, sizeof(K) - 1);
}

static int by_start(const void *a, const void *b)
{
    const cal_event_t *x = a, *y = b;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    return y->allday - x->allday;                   // ganztaegig zuerst
}

bool data_events(cal_event_t *ev, int n, bool de, char *out, size_t cap)
{
    static const char *const WD[2][7] = {
        { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" },
        { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" } };
    qsort(ev, n, sizeof(*ev), by_start);
    size_t o = 0;
    int day = -1;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        time_t a = (time_t)ev[i].start, b = (time_t)ev[i].end - (ev[i].allday ? 1 : 0);
        struct tm s, e;
        localtime_r(&a, &s);
        localtime_r(&b, &e);
        char line[200], until[24] = "";
        size_t l = 0;
        int key = s.tm_year * 366 + s.tm_yday;
        if (key != day) {
            l = snprintf(line, sizeof(line), "%s%s ", o ? "\n" : "", WD[de][s.tm_wday]);
            l += strftime(line + l, sizeof(line) - l, "%Y-%m-%d\n", &s);
        }
        if (key != e.tm_year * 366 + e.tm_yday)     // geht ueber Mitternacht
            strftime(until, sizeof(until), ev[i].allday ? "%Y-%m-%d" : "%Y-%m-%d %H:%M", &e);
        else if (!ev[i].allday && b > a + 1) strftime(until, sizeof(until), "%H:%M", &e);
        if (ev[i].allday)
            l += snprintf(line + l, sizeof(line) - l, "%s%s%s", de ? "ganztägig" : "all day", until[0] ? (de ? " bis " : " until ") : "", until);
        else {
            l += strftime(line + l, sizeof(line) - l, "%H:%M", &s);
            if (until[0]) l += snprintf(line + l, sizeof(line) - l, "-%s", until);
        }
        l += snprintf(line + l, sizeof(line) - l, " %s\n", ev[i].title);
        if (o + l >= cap) return false;
        memcpy(out + o, line, l + 1);
        o += l;
        day = key;
    }
    return true;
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
#define CAL_BYTES_MAX (4 * 1024 * 1024)     // wird beim Laden gelesen, nicht gespeichert
#define EVENTS_MAX 200

typedef struct {
    time_t from, to;
    const char *cancelled;
    cal_event_t *ev;
    int max, n;                    // n: gefunden, -1 = es war kein Kalender
    bool cut;                      // es fehlt etwas
} cal_read_t;

// Liest einen Kalender zu Ende, buf enthaelt schon die ersten got Bytes
static bool read_ical(esp_http_client_handle_t h, char *buf, int got, cal_read_t *c)
{
    ical_t *p = ical_new(0, c->from, c->to, c->ev, c->max);
    if (!p) return false;
    ical_details(p, c->cancelled);
    int total = 0, r = got;
    while (r > 0) {
        ical_feed(p, buf, r);
        total += r;
        if (total >= CAL_BYTES_MAX) { ESP_LOGW(TAG, "Kalender zu gross, Rest ignoriert"); c->cut = true; break; }
        r = esp_http_client_read(h, buf, BODY_MAX - 1);
    }
    c->n = ical_finish(p);
    if (r < 0) return false;
    ESP_LOGI(TAG, "Kalender: %d Termine in %d Tagen aus %d KB", c->n, (int)((c->to - c->from + 43200) / 86400), total / 1024);
    return true;
}

// Die Adresse kommt nicht ins Log, sie kann einen Schluessel enthalten
// Bei einem Kalender stehen die Termine in cal, cal->n bleibt sonst -1
static char *get(const char *url, int *status, cal_read_t *cal)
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
    cal->n = -1;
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
    while (body && got < BODY_MAX - 1 && (r = esp_http_client_read(h, body + got, BODY_MAX - 1 - got)) > 0) {
        got += r;
        if (got == r && data_is_ical(body, got)) {
            if (!read_ical(h, body, got, cal)) { free(body); body = NULL; }
            goto out;
        }
    }
    if (body) body[got] = 0;
    if (r < 0) { free(body); body = NULL; }
out:
    esp_http_client_cleanup(h);
    return body;
}

int data_calendar(const char *url, time_t from, time_t to, const char *cancelled, cal_event_t *ev, int max)
{
    cal_read_t c = { .from = from, .to = to, .cancelled = cancelled, .ev = ev, .max = max };
    int status;
    char *body = get(url, &status, &c);
    bool ok = body && c.n >= 0 && !c.cut && c.n < max;
    if (!ok) ESP_LOGW(TAG, "Kalender nicht gelesen (HTTP %d)", status);
    free(body);
    return ok ? c.n : -1;
}

void data_fetch(const char *url, const char *fields, cJSON *o)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    cal_read_t c = { .from = mktime(&t), .cancelled = M("ENTFÄLLT", "CANCELLED"), .max = EVENTS_MAX };
    t.tm_mday += DATA_CAL_DAYS;
    t.tm_isdst = -1;
    c.to = mktime(&t);
    c.ev = heap_caps_calloc(EVENTS_MAX, sizeof(cal_event_t), MALLOC_CAP_SPIRAM);
    int status = 0;
    char *body = c.ev ? get(url, &status, &c) : NULL, *txt = NULL;
    if (body && c.n >= 0) {                        // aus dem Kalender wird eine Terminliste
        free(body);
        body = heap_caps_malloc(DATA_TEXT_MAX + 1, MALLOC_CAP_SPIRAM);
        if (body && !data_events(c.ev, c.n, lang() == LANG_DE, body, DATA_TEXT_MAX + 1)) c.cut = true;
        if (body && !c.n) strcpy(body, M("Keine Termine in den nächsten 14 Tagen.", "No appointments in the next 14 days."));
    }
    free(c.ev);
    if (!body) {
        ESP_LOGW(TAG, "nicht geladen (HTTP %d)", status);
        cJSON_AddStringToObject(o, M("fehler", "error"), status == 404 ?
            M("Dazu gibt es dort keine Daten.", "There is no data for this.") :
            M("Die Daten sind gerade nicht erreichbar.", "The data is unavailable right now."));
        return;
    }
    if (c.n >= 0) {
        if (c.cut) cJSON_AddBoolToObject(o, M("gekuerzt", "truncated"), true);
        cJSON_AddStringToObject(o, M("daten", "data"), body);
        free(body);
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
