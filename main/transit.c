// Werkzeug "abfahrten": naechste Abfahrten an einer Haltestelle, deutschlandweit.
// Quelle ist Transitous (https://transitous.org), ein freier, ehrenamtlich
// betriebener Fahrplandienst (MOTIS) mit den Daten aller deutschen Verbuende.
// Bedingungen: nicht kommerziell, Programm mit Kontaktangabe im User-Agent.
// Ablauf: Haltestelle per /geocode suchen, dann /stoptimes abfragen.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include "cJSON.h"
#include "config.h"
#include "transit.h"
#include "lang.h"

#ifndef HOST_TEST
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#else
#define ESP_LOGI(t, ...) (printf(__VA_ARGS__), printf("\n"))
#define ESP_LOGW(t, ...) (printf(__VA_ARGS__), printf("\n"))
#define heap_caps_malloc(n, c) malloc(n)
#endif

static const char *TAG = "abfahrten";

#define API        "https://api.transitous.org/api"
#define USER_AGENT "Schlaumeier/1.0 (ESP32-Sprachassistent; +https://github.com/NikolaiRadke)"
#define BODY_MAX   (96 * 1024)

// ---- JSON im PSRAM ----------------------------------------------------------------
// Eine Abfahrtsliste hat viele kleine Knoten; die sollen nicht den knappen
// internen Speicher belegen. free() gibt beide Speicherarten frei.
static void *ps_malloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

static cJSON *parse_psram(const char *s)
{
    cJSON_Hooks h = { .malloc_fn = ps_malloc, .free_fn = free };
    cJSON_InitHooks(&h);
    cJSON *j = cJSON_Parse(s);
    cJSON_InitHooks(NULL);
    return j;
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

static double jnum(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

static bool jtrue(const cJSON *o, const char *k)
{
    return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, k));
}

// ---- Zeit -------------------------------------------------------------------------
// "2026-12-20T16:45:00Z" -> Unix-Zeit (UTC, ohne mktime/Zeitzone)
static time_t parse_utc(const char *s)
{
    int y, mo, d, h, mi, sec = 0;
    if (sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) < 5) return 0;
    y -= mo <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = (long long)era * 146097 + doe - 719468;
    return (time_t)(days * 86400 + h * 3600 + mi * 60 + sec);
}

// ---- Text -------------------------------------------------------------------------
static void copy(char *dst, int cap, const char *src)
{
    snprintf(dst, cap, "%s", src ? src : "");
}

// Ziel kuerzen: "S+U Pankow (Berlin)" -> "S+U Pankow", "Berlin, Weißensee" -> "Weißensee"
static void clean_dest(char *d)
{
    int n = strlen(d);
    if (n > 3 && d[n - 1] == ')') {
        char *p = strrchr(d, '(');
        if (p && p > d) { *p = 0; n = p - d; while (n > 0 && d[n - 1] == ' ') d[--n] = 0; }
    }
    // eigener Ort vorne ist ueberfluessig
    int on = strlen(g_cfg.ort_name);
    if (on && !strncasecmp(d, g_cfg.ort_name, on) && d[on] == ',' && d[on + 1] == ' ' && d[on + 2])
        memmove(d, d + on + 2, strlen(d + on + 2) + 1);
}

static bool same_line(const char *a, const char *b)
{
    // "M4" = "m 4" = "Tram M4"
    char x[16], y[16];
    int i = 0, j = 0;
    for (; *a && i < 15; a++) if (!isspace((unsigned char)*a)) x[i++] = toupper((unsigned char)*a);
    for (; *b && j < 15; b++) if (!isspace((unsigned char)*b)) y[j++] = toupper((unsigned char)*b);
    x[i] = y[j] = 0;
    if (!strcmp(x, y)) return true;
    int lx = strlen(x), ly = strlen(y);
    return lx > ly && ly > 0 && !strcmp(x + lx - ly, y);   // "TRAMM4" endet auf "M4"
}

// ---- Auswerten --------------------------------------------------------------------
bool transit_parse_stoptimes(const char *json, const char *line, int rows, time_t now, dep_board_t *b)
{
    cJSON *j = parse_psram(json);
    if (!j) return false;
    const cJSON *st = cJSON_GetObjectItemCaseSensitive(j, "stopTimes");
    if (!cJSON_IsArray(st)) { cJSON_Delete(j); return false; }
    if (!b->name[0]) {
        copy(b->name, sizeof(b->name), jstr(cJSON_GetObjectItemCaseSensitive(j, "place"), "name"));
        clean_dest(b->name);
    }
    if (rows > DEP_ROWS) rows = DEP_ROWS;
    b->n = 0;
    bool clock_ok = now > 1700000000;   // Uhrzeit per SNTP gestellt?
    const cJSON *e;
    cJSON_ArrayForEach(e, st) {
        if (b->n >= rows) break;
        const cJSON *pl = cJSON_GetObjectItemCaseSensitive(e, "place");
        const char *ln = jstr(e, "routeShortName");
        if (!ln[0]) ln = jstr(e, "displayName");
        if (!ln[0]) ln = jstr(e, "tripShortName");
        if (line && line[0] && !same_line(ln, line) && !same_line(jstr(e, "displayName"), line)) continue;
        time_t dep = parse_utc(jstr(pl, "departure"));
        time_t sched = parse_utc(jstr(pl, "scheduledDeparture"));
        if (!dep) dep = sched;
        if (!dep) continue;
        if (clock_ok && dep < now - 30) continue;   // schon weg

        dep_row_t *r = &b->r[b->n++];
        memset(r, 0, sizeof(*r));
        copy(r->line, sizeof(r->line), ln);
        copy(r->dest, sizeof(r->dest), jstr(e, "headsign"));
        if (!r->dest[0]) copy(r->dest, sizeof(r->dest), jstr(cJSON_GetObjectItemCaseSensitive(e, "tripTo"), "name"));
        clean_dest(r->dest);
        r->cancelled = jtrue(e, "cancelled") || jtrue(e, "tripCancelled") || jtrue(pl, "cancelled");
        r->delay = jtrue(e, "realTime") && sched ? (int)((dep - sched) / 60) : -1;
        r->t = dep;
        struct tm t;
        localtime_r(&dep, &t);
        snprintf(r->clock, sizeof(r->clock), "%02d:%02d", t.tm_hour, t.tm_min);
        dep_format_when(r, clock_ok ? now : 0);
    }
    cJSON_Delete(j);
    return true;
}

void transit_describe(const dep_board_t *b, int rows, char *out, int cap)
{
    int n = snprintf(out, cap, "%s:", b->name);
    if (!b->n) n += snprintf(out + n, cap > n ? cap - n : 0, M(" gerade keine Abfahrten.", " no departures right now."));
    for (int i = 0; i < b->n && i < rows && n < cap; i++) {
        const dep_row_t *r = &b->r[i];
        n += snprintf(out + n, cap - n, M("\n%s nach %s um %s (%s)%s", "\n%s to %s at %s (%s)%s"), r->line, r->dest, r->clock,
                      r->when, r->cancelled ? M(", faellt aus", ", cancelled") : "");
        if (n < cap && !r->cancelled && r->delay > 0)
            n += snprintf(out + n, cap - n, M(", %d min verspaetet", ", %d min late"), r->delay);
    }
}

#ifndef HOST_TEST
// ---- HTTP -------------------------------------------------------------------------
static char *http_get(const char *url, int *status)
{
    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        .buffer_size = 4096,
        .user_agent = USER_AGENT,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    char *body = NULL;
    *status = 0;
    if (esp_http_client_open(h, 0) == ESP_OK) {
        esp_http_client_fetch_headers(h);
        *status = esp_http_client_get_status_code(h);
        body = heap_caps_malloc(BODY_MAX, MALLOC_CAP_SPIRAM);
        int got = 0, r;
        while (body && (r = esp_http_client_read(h, body + got, BODY_MAX - 1 - got)) > 0) {
            got += r;
            if (got >= BODY_MAX - 1) break;
        }
        if (body) body[got] = 0;
        if (*status != 200) ESP_LOGW(TAG, "HTTP %d: %.120s", *status, body ? body : "");
    } else {
        ESP_LOGW(TAG, "keine Verbindung");
    }
    esp_http_client_cleanup(h);
    return body;
}

static void url_encode(const char *in, char *out, int cap)
{
    static const char *hex = "0123456789ABCDEF";
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n < cap - 4; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') out[n++] = *p;
        else { out[n++] = '%'; out[n++] = hex[*p >> 4]; out[n++] = hex[*p & 15]; }
    }
    out[n] = 0;
}

// Gefundene Haltestellen merken: spart Anfragen bei der naechsten Frage
typedef struct { char query[64]; char id[96]; char name[48]; double lat, lon; } stop_t;
#define CACHE_N 6
static EXT_RAM_BSS_ATTR stop_t s_cache[CACHE_N];
static int s_cache_next;

static double dist_km(double la1, double lo1, double la2, double lo2)
{
    double x = (lo2 - lo1) * cos((la1 + la2) * M_PI / 360.0) * 111.32;
    double y = (la2 - la1) * 110.57;
    return sqrt(x * x + y * y);
}

static bool find_stop(const char *query, bool nearest, stop_t *out)
{
    for (int i = 0; i < CACHE_N; i++)
        if (s_cache[i].id[0] && !strcasecmp(s_cache[i].query, query)) { *out = s_cache[i]; return true; }

    char q[200], url[400];
    url_encode(query, q, sizeof(q));
    snprintf(url, sizeof(url), API "/v1/geocode?text=%s&type=STOP&numResults=5&language=%s&place=%.4f,%.4f",
             q, lang_code(), g_cfg.ort_lat, g_cfg.ort_lon);
    int status;
    char *body = http_get(url, &status);
    if (!body) return false;
    cJSON *j = status == 200 ? parse_psram(body) : NULL;
    free(body);
    if (!cJSON_IsArray(j)) { cJSON_Delete(j); return false; }
    const cJSON *best = NULL, *m;
    double best_d = 1e9;
    cJSON_ArrayForEach(m, j) {
        if (!jstr(m, "id")[0]) continue;
        if (!best) { best = m; if (!nearest) break; }
        double d = dist_km(g_cfg.ort_lat, g_cfg.ort_lon, jnum(m, "lat"), jnum(m, "lon"));
        if (d < best_d) { best_d = d; best = m; }
    }
    bool ok = best != NULL;
    if (ok) {
        memset(out, 0, sizeof(*out));
        copy(out->query, sizeof(out->query), query);
        copy(out->id, sizeof(out->id), jstr(best, "id"));
        copy(out->name, sizeof(out->name), jstr(best, "name"));
        out->lat = jnum(best, "lat");
        out->lon = jnum(best, "lon");
        s_cache[s_cache_next] = *out;
        s_cache_next = (s_cache_next + 1) % CACHE_N;
        ESP_LOGI(TAG, "\"%s\" -> %s (%s)", query, out->name, out->id);
    }
    cJSON_Delete(j);
    return ok;
}

bool transit_departures(const char *stop, bool nearest, const char *line, int rows,
                        dep_board_t *b, char *err, int err_len)
{
    memset(b, 0, sizeof(*b));
    err[0] = 0;
    stop_t s;
    if (!find_stop(stop, nearest, &s)) {
        snprintf(err, err_len, M("Haltestelle \"%s\" nicht gefunden oder Fahrplandienst nicht erreichbar", "Stop \"%s\" not found or timetable service unreachable"), stop);
        return false;
    }
    copy(b->name, sizeof(b->name), s.name);
    clean_dest(b->name);
    char id[200], url[480];
    url_encode(s.id, id, sizeof(id));
    // Mit Linienfilter mehr holen, damit danach genug uebrig bleiben
    int n = line && line[0] ? 30 : rows + 4;
    snprintf(url, sizeof(url), API "/v5/stoptimes?stopId=%s&n=%d&withAlerts=false&language=%s", id, n, lang_code());
    int status;
    char *body = http_get(url, &status);
    bool ok = body && status == 200 && transit_parse_stoptimes(body, line, rows, time(NULL), b);
    free(body);
    if (!ok) snprintf(err, err_len, M("Fahrplandienst nicht erreichbar (HTTP %d)", "Timetable service unreachable (HTTP %d)"), status);
    else ESP_LOGI(TAG, "%s: %d Abfahrten", b->name, b->n);
    return ok;
}
#endif
