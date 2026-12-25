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
#define EXT_RAM_BSS_ATTR
#endif

static const char *TAG = "abfahrten";

#define API        "https://api.transitous.org/api"
#define USER_AGENT "Schlaumeier/1.0 (ESP32-Sprachassistent; +https://github.com/NikolaiRadke)"
#define BODY_MAX   (384 * 1024)    // PSRAM; lange Verbindungen bringen alle Zwischenhalte mit

// ---- JSON im PSRAM ----------------------------------------------------------------
// Eine Abfahrtsliste hat viele kleine Knoten; die sollen nicht den knappen
// internen Speicher belegen. free() gibt beide Speicherarten frei.
static void *ps_malloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

cJSON *json_parse_psram(const char *s)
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
    cJSON *j = json_parse_psram(json);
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

// ---- Verbindungen -------------------------------------------------------------------
static time_t leg_time(const cJSON *l, const char *k) { return parse_utc(jstr(l, k)); }

static bool parse_trip(const cJSON *it, route_trip_t *t)
{
    memset(t, 0, sizeof(*t));
    t->dep = leg_time(it, "startTime");
    t->arr = leg_time(it, "endTime");
    if (!t->dep || !t->arr) return false;
    int rides = 0;
    const cJSON *l;
    cJSON_ArrayForEach(l, cJSON_GetObjectItemCaseSensitive(it, "legs")) {
        if (jtrue(l, "cancelled")) return false;
        time_t dep = leg_time(l, "startTime"), arr = leg_time(l, "endTime");
        bool walk = !strcmp(jstr(l, "mode"), "WALK");
        if (walk && arr - dep < 120) continue;      // nur ueber den Bahnsteig
        if (t->n >= ROUTE_LEGS) return false;
        route_leg_t *g = &t->leg[t->n++];
        const cJSON *f = cJSON_GetObjectItemCaseSensitive(l, "from"), *to = cJSON_GetObjectItemCaseSensitive(l, "to");
        g->dep = dep;
        g->arr = arr;
        g->delay = -1;
        if (walk) continue;
        rides++;
        const char *ln = jstr(l, "displayName");       // "ICE 699", wo routeShortName nur "11" sagt
        if (!ln[0]) ln = jstr(l, "routeShortName");
        if (!ln[0]) ln = jstr(l, "tripShortName");
        copy(g->line, sizeof(g->line), ln[0] ? ln : "?");
        char *zug = strstr(g->line, " (");              // "RE1 (73744)": Zugnummer weg
        if (zug) *zug = 0;
        copy(g->from, sizeof(g->from), jstr(f, "name"));
        copy(g->to, sizeof(g->to), jstr(to, "name"));
        copy(g->dest, sizeof(g->dest), jstr(l, "headsign"));
        const char *tr = jstr(f, "track");              // "Pos. 6" an der Tram hilft niemandem
        if (isdigit((unsigned char)tr[0])) snprintf(g->track, sizeof(g->track), "%.*s", (int)strcspn(tr, " "), tr);
        clean_dest(g->from);
        clean_dest(g->to);
        clean_dest(g->dest);
        time_t sched = leg_time(l, "scheduledStartTime");
        if (jtrue(l, "realTime") && sched) g->delay = (int)((dep - sched) / 60);
    }
    t->transfers = rides > 1 ? rides - 1 : 0;
    return t->n > 0;
}

#define PLAN_MAX 10
bool transit_parse_plan(const char *json, route_t *r)
{
    r->n = 0;
    cJSON *j = json_parse_psram(json);
    if (!j) return false;
    const cJSON *its = cJSON_GetObjectItemCaseSensitive(j, "itineraries"), *it;
    bool ok = cJSON_IsArray(its);
    // Der Dienst liefert auch Verbindungen, die frueher losgehen und spaeter ankommen als eine
    // andere (dafuer mit weniger Umstiegen). Die lohnen nicht.
    static EXT_RAM_BSS_ATTR route_trip_t c[PLAN_MAX];
    int n = 0;
    cJSON_ArrayForEach(it, its) if (n < PLAN_MAX && parse_trip(it, &c[n])) n++;
    for (int k = 0; k < n && r->n < ROUTE_TRIPS; k++) {
        int i = r->arrive ? n - 1 - k : k;      // Ankunft vorgegeben: spaeteste Abfahrt zuerst
        bool worse = false;
        for (int o = 0; o < n && !worse; o++) {
            // Ein Umstieg mehr muss mindestens drei Minuten bringen
            time_t ao = c[o].arr + c[o].transfers * 180, ai = c[i].arr + c[i].transfers * 180;
            if (o == i || c[o].dep < c[i].dep || ao > ai) continue;
            worse = c[o].dep > c[i].dep || ao < ai || o < i;
        }
        if (!worse) r->trip[r->n++] = c[i];
    }
    // Zu Fuss genauso schnell oder gar keine Verbindung: der reine Fussweg
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(j, "direct")) {
        if (!parse_trip(it, &c[0])) continue;
        if (r->n && c[0].arr - c[0].dep > r->trip[0].arr - r->trip[0].dep + 180) continue;
        r->trip[0] = c[0];
        r->n = 1;
        break;
    }
    cJSON_Delete(j);
    return ok;
}

static void clock_of(time_t t, char *out)
{
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, 6, "%H:%M", &tm);
}

void transit_describe_route(const route_t *r, char *out, int cap)
{
    char a[8], b[8];
    int n = snprintf(out, cap, M("Von %s nach %s.", "From %s to %s."), r->from, r->to);
    for (int i = 0; i < r->n && n < cap; i++) {
        const route_trip_t *t = &r->trip[i];
        clock_of(t->dep, a);
        clock_of(t->arr, b);
        n += snprintf(out + n, cap - n, M("\n%d) los %s, an %s, %d min, %d x umsteigen:", "\n%d) leave %s, arrive %s, %d min, %d changes:"),
                      i + 1, a, b, (int)((t->arr - t->dep + 30) / 60), t->transfers);
        for (int k = 0; k < t->n && n < cap; k++) {
            const route_leg_t *l = &t->leg[k];
            const char *sep = k ? ";" : "";
            if (!l->line[0]) {
                n += snprintf(out + n, cap - n, M("%s %d min zu Fuss", "%s %d min walk"), sep, (int)((l->arr - l->dep + 30) / 60));
                continue;
            }
            clock_of(l->dep, a);
            clock_of(l->arr, b);
            n += snprintf(out + n, cap - n, M("%s %s Richtung %s um %s ab %s%s%s bis %s (an %s)", "%s %s towards %s at %s from %s%s%s to %s (arr %s)"),
                          sep, l->line, l->dest, a, l->from, l->track[0] ? M(" Gleis ", " platform ") : "", l->track, l->to, b);
            if (n < cap && l->delay > 0) n += snprintf(out + n, cap - n, M(", %d min verspaetet", ", %d min late"), l->delay);
        }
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
    cJSON *j = status == 200 ? json_parse_psram(body) : NULL;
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

// ---- Verbindungssuche ---------------------------------------------------------------
typedef struct { char place[112]; char name[64]; double lat, lon; } spot_t;   // place: "lat,lon" oder Haltestellen-ID

static bool is_home(const char *s)
{
    static const char *const H[] = { "", "zuhause", "zu hause", "nach hause", "daheim", "hause", "hier", "von hier", "ab hier", "home", "here", "from here", "current location", NULL };
    for (int i = 0; H[i]; i++) if (!strcasecmp(s, H[i])) return true;
    return false;
}

static bool home_coords(void) { return g_cfg.heim_lat || g_cfg.heim_lon; }
bool transit_has_home(void) { return home_coords() || g_cfg.haltestellen[0]; }

// Haltestelle, Adresse oder Ort suchen, in der Naehe zuerst
static bool find_spot(const char *query, const char *type, spot_t *o)
{
    char q[300], url[520];
    url_encode(query, q, sizeof(q));
    double lat = home_coords() ? g_cfg.heim_lat : g_cfg.ort_lat, lon = home_coords() ? g_cfg.heim_lon : g_cfg.ort_lon;
    snprintf(url, sizeof(url), API "/v1/geocode?text=%s%s&numResults=5&language=%s&place=%.3f,%.3f&placeBias=5", q, type, lang_code(), lat, lon);
    int status;
    char *body = http_get(url, &status);
    cJSON *j = body && status == 200 ? json_parse_psram(body) : NULL;
    free(body);
    const cJSON *m = cJSON_GetArrayItem(j, 0);
    bool ok = m && (jnum(m, "lat") || jnum(m, "lon"));
    if (ok) {
        o->lat = jnum(m, "lat");
        o->lon = jnum(m, "lon");
        const char *hn = jstr(m, "houseNumber"), *st = jstr(m, "street");
        if (!strcmp(jstr(m, "type"), "ADDRESS") && st[0]) snprintf(o->name, sizeof(o->name), "%.40s%s%.10s", st, hn[0] ? " " : "", hn);
        else copy(o->name, sizeof(o->name), jstr(m, "name"));
        clean_dest(o->name);
        if (!strcmp(jstr(m, "type"), "STOP") && jstr(m, "id")[0]) copy(o->place, sizeof(o->place), jstr(m, "id"));
        else snprintf(o->place, sizeof(o->place), "%.5f,%.5f", o->lat, o->lon);
    }
    cJSON_Delete(j);
    return ok;
}

bool transit_geocode(const char *address, float *lat, float *lon, char *found, int cap)
{
    spot_t s;
    if (!find_spot(address, "&type=ADDRESS", &s)) return false;
    *lat = s.lat;
    *lon = s.lon;
    copy(found, cap, s.name);
    return true;
}

static bool resolve(const char *what, spot_t *o)
{
    if (!is_home(what)) return find_spot(what, "", o);
    if (home_coords()) {
        snprintf(o->place, sizeof(o->place), "%.5f,%.5f", g_cfg.heim_lat, g_cfg.heim_lon);
        copy(o->name, sizeof(o->name), T("Zuhause", "Home", "Casa", "Maison", "Casa"));
        return true;
    }
    // Keine Adresse hinterlegt: ab der ersten Heimat-Haltestelle
    char first[64];
    snprintf(first, sizeof(first), "%.*s", (int)strcspn(g_cfg.haltestellen, ";"), g_cfg.haltestellen);
    stop_t s;
    if (!first[0] || !find_stop(first, true, &s)) return false;
    copy(o->place, sizeof(o->place), s.id);
    copy(o->name, sizeof(o->name), s.name);
    clean_dest(o->name);
    return true;
}

bool transit_route(const char *from, const char *to, time_t when, bool arrive, route_t *r, char *err, int err_len)
{
    memset(r, 0, sizeof(*r));
    err[0] = 0;
    spot_t a, b;
    bool ok_a = resolve(from, &a);
    if (!ok_a || !resolve(to, &b)) {
        snprintf(err, err_len, M("\"%s\" nicht gefunden oder Fahrplandienst nicht erreichbar", "\"%s\" not found or timetable service unreachable"), ok_a ? to : from);
        return false;
    }
    copy(r->from, sizeof(r->from), a.name);
    copy(r->to, sizeof(r->to), b.name);
    char pa[340], pb[340], url[900], t[40] = "";
    url_encode(a.place, pa, sizeof(pa));
    url_encode(b.place, pb, sizeof(pb));
    if (!when) arrive = false;
    r->arrive = arrive;
    if (when) {
        struct tm tm;
        gmtime_r(&when, &tm);
        strftime(t, sizeof(t), "&time=%Y-%m-%dT%H:%M:00Z", &tm);
    }
    snprintf(url, sizeof(url), API "/v5/plan?fromPlace=%s&toPlace=%s%s&arriveBy=%s&numItineraries=%d&detailedTransfers=false&detailedLegs=false&language=%s",
             pa, pb, t, arrive ? "true" : "false", ROUTE_TRIPS + 2, lang_code());
    int status;
    char *body = http_get(url, &status);
    bool ok = body && status == 200 && transit_parse_plan(body, r);
    free(body);
    if (!ok) snprintf(err, err_len, M("Fahrplandienst nicht erreichbar (HTTP %d)", "Timetable service unreachable (HTTP %d)"), status);
    else if (!r->n) snprintf(err, err_len, "%s", M("Keine Verbindung gefunden", "No connection found"));
    else ESP_LOGI(TAG, "Verbindung: %d Treffer", r->n);
    return ok && r->n;
}
#endif
