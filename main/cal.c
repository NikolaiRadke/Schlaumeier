// Kalender: laedt die iCal-Adressen aus schlaumeier.txt im Hintergrund, behaelt die
// Termine der naechsten 60 Tage im PSRAM und als kalender.dat im Flash-Speicher
// (damit nach dem Einschalten sofort etwas da ist). Nur lesend.
// Die Adressen enthalten oft einen geheimen Schluessel: sie kommen nie ins Log.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cal.h"
#include "ical.h"
#include "config.h"
#include "storage.h"
#include "net.h"
#include "lang.h"
#include "ui.h"

// Abschneiden langer Titel ist hier gewollt
#pragma GCC diagnostic ignored "-Wformat-truncation"

static const char *TAG = "kalender";

#define CAL_MAX      300                 // Termine insgesamt
#define WINDOW_DAYS  60
#define REFRESH_S    (3 * 3600)
#define RETRY_S      (30 * 60)           // nach einem Fehler
#define BODY_CAP     (8 * 1024 * 1024)   // groessere Kalender werden abgeschnitten
#define CHUNK        2048
#define CACHE_FILE   "kalender.dat"
#define CACHE_MAGIC  0x314C414Bu         // "KAL1"
#define USER_AGENT   "Schlaumeier/1.0"

typedef struct { uint32_t magic; int32_t n; int64_t fetched; } cache_hdr_t;

static cal_event_t *s_ev;          // sortiert nach Beginn
static int s_n;
static time_t s_fetched;           // letzter vollstaendiger Durchlauf
static SemaphoreHandle_t s_mx;
static volatile bool s_busy, s_abort;
static int s_done_version = -1;    // g_cal.version beim letzten Durchlauf
static time_t s_next;              // naechster Versuch
static volatile bool s_cache_dirty;

static void lock(void) { xSemaphoreTake(s_mx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mx); }

bool cal_configured(void)
{
    for (int i = 0; i < CAL_N; i++) if (g_cal.url[i][0]) return true;
    return false;
}

static int cmp_ev(const void *a, const void *b)
{
    const cal_event_t *x = a, *y = b;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    if (x->allday != y->allday) return x->allday ? -1 : 1;   // ganztaegig zuerst
    return 0;
}

// ---- Zwischenspeicher ------------------------------------------------------------
static void cache_save(void)
{
    size_t len = sizeof(cache_hdr_t) + (size_t)s_n * sizeof(cal_event_t);
    uint8_t *b = heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
    if (!b) return;
    cache_hdr_t h = { CACHE_MAGIC, s_n, s_fetched };
    memcpy(b, &h, sizeof(h));
    memcpy(b + sizeof(h), s_ev, (size_t)s_n * sizeof(cal_event_t));
    if (!storage_write_bin(CACHE_FILE, b, len)) ESP_LOGW(TAG, "Zwischenspeicher nicht geschrieben");
    free(b);
}

static void cache_load(void)
{
    size_t len = 0;
    char *b = storage_read(CACHE_FILE, &len);
    if (!b) return;
    cache_hdr_t h;
    if (len >= sizeof(h)) {
        memcpy(&h, b, sizeof(h));
        if (h.magic == CACHE_MAGIC && h.n >= 0 && h.n <= CAL_MAX &&
            len >= sizeof(h) + (size_t)h.n * sizeof(cal_event_t)) {
            const cal_event_t *e = (const cal_event_t *)(b + sizeof(h));
            int n = 0;
            for (int i = 0; i < h.n; i++)        // nur Kalender, die noch eingetragen sind
                if (e[i].cal < CAL_N && g_cal.url[e[i].cal][0]) s_ev[n++] = e[i];
            s_n = n;
            s_fetched = (time_t)h.fetched;
            ESP_LOGI(TAG, "%d Termine aus dem Zwischenspeicher", n);
        }
    }
    free(b);
}

void cal_init(void)
{
    if (s_mx) return;
    s_mx = xSemaphoreCreateMutex();
    s_ev = heap_caps_calloc(CAL_MAX, sizeof(cal_event_t), MALLOC_CAP_SPIRAM);
    if (!s_ev) { ESP_LOGE(TAG, "kein Speicher"); return; }
    if (cal_configured()) cache_load();
    else if (storage_exists(CACHE_FILE)) storage_remove(CACHE_FILE);
}

void cal_status(int *n, time_t *fetched)
{
    if (n) *n = s_n;
    if (fetched) *fetched = s_fetched;
}

// ---- Laden -----------------------------------------------------------------------
static bool has_vcalendar(const char *b, int n)
{
    static const char K[] = "BEGIN:VCALENDAR";
    for (int i = 0; i + (int)sizeof(K) - 1 <= n; i++)
        if (!strncasecmp(b + i, K, sizeof(K) - 1)) return true;
    return false;
}

// Einen Kalender laden. Gibt die Zahl der Termine zurueck, -1 bei einem Fehler.
static int fetch_one(int idx, const char *src, time_t ws, time_t we, cal_event_t *out, int max)
{
    char *url = heap_caps_malloc(sizeof(g_cal.url[0]) + 16, MALLOC_CAP_SPIRAM);
    char *buf = heap_caps_malloc(CHUNK, MALLOC_CAP_SPIRAM);
    if (!url || !buf) { free(url); free(buf); return -1; }
    // webcal:// ist nur ein anderer Name fuer https://
    if (!strncasecmp(src, "webcal://", 9)) snprintf(url, sizeof(g_cal.url[0]) + 16, "https://%s", src + 9);
    else if (!strncasecmp(src, "webcals://", 10)) snprintf(url, sizeof(g_cal.url[0]) + 16, "https://%s", src + 10);
    else snprintf(url, sizeof(g_cal.url[0]) + 16, "%s", src);

    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .buffer_size = 4096,
        .buffer_size_tx = 1024,
        .user_agent = USER_AGENT,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    int result = -1;
    if (!h) goto out;
    int status = 0;
    for (int hop = 0; hop < 5; hop++) {
        if (esp_http_client_open(h, 0) != ESP_OK) { ESP_LOGW(TAG, "Kalender %d: keine Verbindung", idx + 1); goto out; }
        esp_http_client_fetch_headers(h);
        status = esp_http_client_get_status_code(h);
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) break;
        // Weiterleitung: neue Adresse aus "Location" (nicht ins Log, kann auch geheim sein)
        esp_http_client_flush_response(h, NULL);
        esp_http_client_close(h);
        if (esp_http_client_set_redirection(h) != ESP_OK) { ESP_LOGW(TAG, "Kalender %d: Weiterleitung ohne Ziel", idx + 1); goto out; }
    }
    if (status != 200) { ESP_LOGW(TAG, "Kalender %d: HTTP %d", idx + 1, status); goto out; }

    ical_t *p = ical_new(idx, ws, we, out, max);
    if (!p) goto out;
    size_t total = 0;
    bool first = true, ok = true;
    int r;
    while ((r = esp_http_client_read(h, buf, CHUNK)) > 0) {
        if (s_abort) { ok = false; break; }
        if (first) {
            first = false;
            if (!has_vcalendar(buf, r)) { ESP_LOGW(TAG, "Kalender %d: keine iCal-Datei", idx + 1); ok = false; break; }
        }
        ical_feed(p, buf, r);
        total += r;
        if (total >= BODY_CAP) { ESP_LOGW(TAG, "Kalender %d: zu gross, Rest ignoriert", idx + 1); break; }
    }
    if (r < 0) ok = false;
    if (first) ok = false;     // leer
    int n = ical_finish(p);
    if (ok) {
        result = n;
        ESP_LOGI(TAG, "Kalender %d (%s): %d Termine aus %u KB", idx + 1, g_cal.name[idx], n, (unsigned)(total / 1024));
    }
out:
    if (h) esp_http_client_cleanup(h);
    free(url);
    free(buf);
    return result;
}

static void fetch_task(void *arg)
{
    int ver = (int)(intptr_t)arg;
    char (*urls)[sizeof(g_cal.url[0])] = heap_caps_malloc(sizeof(g_cal.url), MALLOC_CAP_SPIRAM);
    cal_event_t *all = heap_caps_calloc(CAL_N * CAL_MAX, sizeof(cal_event_t), MALLOC_CAP_SPIRAM);
    cal_event_t *tmp = heap_caps_calloc(CAL_MAX, sizeof(cal_event_t), MALLOC_CAP_SPIRAM);
    time_t now = time(NULL);
    bool any_fail = false;
    if (!urls || !all || !tmp) { any_fail = true; goto done; }
    memcpy(urls, g_cal.url, sizeof(g_cal.url));

    // Fenster: heute 0 Uhr bis in 60 Tagen
    struct tm t;
    localtime_r(&now, &t);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    time_t ws = mktime(&t);
    t.tm_mday += WINDOW_DAYS;
    t.tm_isdst = -1;
    time_t we = mktime(&t);

    int na = 0;
    for (int i = 0; i < CAL_N && !s_abort; i++) {
        if (!urls[i][0]) continue;
        int n = fetch_one(i, urls[i], ws, we, tmp, CAL_MAX);
        if (n >= 0) {
            memcpy(all + na, tmp, n * sizeof(cal_event_t));
            na += n;
        } else {
            // Fehler: die alten Termine dieses Kalenders behalten
            any_fail = true;
            lock();
            for (int k = 0; k < s_n; k++) if (s_ev[k].cal == i) all[na++] = s_ev[k];
            unlock();
        }
    }
    if (s_abort) { any_fail = true; goto done; }
    qsort(all, na, sizeof(cal_event_t), cmp_ev);
    // Doppelte (derselbe Termin in zwei Kalendern) nur einmal
    int nd = 0;
    for (int k = 0; k < na; k++) {
        bool dup = false;
        for (int j = nd - 1; j >= 0 && all[j].start == all[k].start; j--)
            if (all[j].allday == all[k].allday && !strcmp(all[j].title, all[k].title)) { dup = true; break; }
        if (!dup) all[nd++] = all[k];
    }
    na = nd;
    if (na > CAL_MAX) na = CAL_MAX;
    lock();
    memcpy(s_ev, all, na * sizeof(cal_event_t));
    s_n = na;
    s_fetched = now;
    s_cache_dirty = true;   // schreibt cal_tick: Flash-Schreiben geht nicht aus einer Task mit PSRAM-Stack
    unlock();
    s_done_version = ver;
    ESP_LOGI(TAG, "%d Termine in den naechsten %d Tagen", na, WINDOW_DAYS);
done:
    s_next = time(NULL) + (s_abort ? 60 : any_fail ? RETRY_S : REFRESH_S);
    free(urls);
    free(all);
    free(tmp);
    s_busy = false;
    vTaskDeleteWithCaps(NULL);
}

void cal_tick(time_t now, bool session)
{
    if (!s_ev || s_busy || session) return;
    if (s_cache_dirty) {
        s_cache_dirty = false;
        lock();
        cache_save();
        unlock();
    }
    if (!cal_configured()) {
        if (s_n) { lock(); s_n = 0; unlock(); storage_remove(CACHE_FILE); }
        return;
    }
    if (!net_wifi_connected() || !net_time_valid()) return;
    // neu laden: nach einer Aenderung der Adressen sofort, sonst nach Plan; hoechstens einmal pro Minute
    if (s_done_version == g_cal.version && now < s_next) return;
    static time_t last_start;
    if (now - last_start < 60) return;
    last_start = now;
    s_busy = true;
    s_abort = false;
    if (xTaskCreatePinnedToCoreWithCaps(fetch_task, "kalender", 10240, (void *)(intptr_t)g_cal.version, 2, NULL,
                                        tskNO_AFFINITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_busy = false;
        ESP_LOGW(TAG, "Task nicht gestartet");
    }
}

bool cal_busy(void) { return s_busy; }

void cal_pause(void)
{
    if (!s_busy) return;
    s_abort = true;
    // kurz warten, damit die TLS-Verbindung frei ist, bevor das Gespraech eine aufbaut
    for (int i = 0; i < 40 && s_busy; i++) vTaskDelay(pdMS_TO_TICKS(50));
}

// ---- Abfragen --------------------------------------------------------------------
static time_t midnight(time_t now, int add_days)
{
    struct tm t;
    localtime_r(&now, &t);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_mday += add_days;
    t.tm_isdst = -1;
    return mktime(&t);
}

static time_t ev_end(const cal_event_t *e)
{
    if (e->end > e->start) return e->end;
    return e->allday ? midnight(e->start, 1) : e->start;
}

int cal_upcoming(time_t now, char lines[][64], int max)
{
    if (!s_ev || !s_n || now < 1700000000) return 0;
    time_t d0 = midnight(now, 0), d1 = midnight(now, 1), d2 = midnight(now, 2), d7 = midnight(now, 7);
    int n = 0;
    lock();
    for (int i = 0; i < s_n && n < max; i++) {
        const cal_event_t *e = &s_ev[i];
        if (e->start >= d7) break;
        time_t end = ev_end(e);
        if (end <= now) continue;
        struct tm t;
        localtime_r(&e->start, &t);
        if (e->start < d1) {   // heute (auch schon begonnene)
            if (e->allday || e->start < d0)
                snprintf(lines[n], 64, "%s: %s", T("Heute", "Today", "Hoy", "Aujourd’hui", "Oggi"), e->title);
            else
                snprintf(lines[n], 64, "%d:%02d %s", t.tm_hour, t.tm_min, e->title);
        } else if (e->start < d2) {
            const char *m = T("Morgen", "Tomorrow", "Mañana", "Demain", "Domani");
            if (e->allday) snprintf(lines[n], 64, "%s: %s", m, e->title);
            else snprintf(lines[n], 64, "%s %d:%02d %s", m, t.tm_hour, t.tm_min, e->title);
        } else {
            const char *wd = lang_weekday_short(t.tm_wday);
            if (e->allday) snprintf(lines[n], 64, "%s: %s", wd, e->title);
            else snprintf(lines[n], 64, "%s %d:%02d %s", wd, t.tm_hour, t.tm_min, e->title);
        }
        n++;
    }
    unlock();
    return n;
}

// ---- Werkzeug "termine" ----------------------------------------------------------
cJSON *cal_tool(void)
{
    if (!cal_configured()) return NULL;
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "type", "function");
    cJSON_AddStringToObject(t, "name", "termine");
    cJSON_AddStringToObject(t, "description", M(
        "Liest die Termine aus den Kalendern des Nutzers (nur lesen, die nächsten 60 Tage) und zeigt sie an. "
        "Für Fragen wie \"Was steht heute an?\", \"Hab ich am Freitag was?\", \"Wann kommt die gelbe Tonne?\". "
        "Ohne Angaben: die Termine von heute.",
        "Reads the appointments from the user's calendars (read only, the next 60 days) and shows them. "
        "For questions like \"What's on today?\", \"Do I have anything on Friday?\", \"When is the next bin collection?\". "
        "Without arguments: today's appointments."));
    cJSON *par = cJSON_AddObjectToObject(t, "parameters");
    cJSON_AddStringToObject(par, "type", "object");
    cJSON *props = cJSON_AddObjectToObject(par, "properties");
    cJSON *d = cJSON_AddObjectToObject(props, "datum");
    cJSON_AddStringToObject(d, "type", "string");
    cJSON_AddStringToObject(d, "description", M("Erster Tag als JJJJ-MM-TT, Standard heute", "First day as YYYY-MM-DD, default today"));
    cJSON *g = cJSON_AddObjectToObject(props, "tage");
    cJSON_AddStringToObject(g, "type", "integer");
    cJSON_AddStringToObject(g, "description", M("Anzahl Tage ab datum (1 bis 14), Standard 1", "Number of days from datum (1 to 14), default 1"));
    cJSON *s = cJSON_AddObjectToObject(props, "suche");
    cJSON_AddStringToObject(s, "type", "string");
    cJSON_AddStringToObject(s, "description", M(
        "Suchwort im Titel, z. B. \"Tonne\" oder \"Zahnarzt\": sucht in den nächsten 60 Tagen statt an bestimmten Tagen",
        "Word in the title, e.g. \"bin\" or \"dentist\": searches the next 60 days instead of particular days"));
    int nk = 0;
    for (int i = 0; i < CAL_N; i++) if (g_cal.url[i][0] && g_cal.name[i][0]) nk++;
    if (nk > 1) {
        cJSON *k = cJSON_AddObjectToObject(props, "kalender");
        cJSON_AddStringToObject(k, "type", "string");
        cJSON_AddStringToObject(k, "description", M("Nur dieser Kalender; leer = alle", "Only this calendar; empty = all"));
        cJSON *en = cJSON_AddArrayToObject(k, "enum");
        for (int i = 0; i < CAL_N; i++)
            if (g_cal.url[i][0] && g_cal.name[i][0]) cJSON_AddItemToArray(en, cJSON_CreateString(g_cal.name[i]));
    }
    return t;
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

// Gross/Kleinschreibung egal (nur ASCII; Umlaute muessen passen)
static bool contains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (!n) return true;
    for (; *hay; hay++) if (!strncasecmp(hay, needle, n)) return true;
    return false;
}

static void fmt_day(char *out, int cap, const struct tm *t)
{
    if (lang() == LANG_DE) snprintf(out, cap, "%s %d.%d.", lang_weekday_short(t->tm_wday), t->tm_mday, t->tm_mon + 1);
    else snprintf(out, cap, "%s %d/%d", lang_weekday_short(t->tm_wday), t->tm_mday, t->tm_mon + 1);
}

#define SHOW_MAX 12

char *cal_tool_run(const cJSON *a, bool *widget)
{
    cJSON *o = cJSON_CreateObject();
    time_t now = time(NULL);
    if (!s_ev || (!s_n && !s_fetched)) {
        cJSON_AddBoolToObject(o, "ok", false);
        cJSON_AddStringToObject(o, M("hinweis", "note"), M(
            "Die Kalender sind noch nicht geladen. Das passiert im Hintergrund, sobald WLAN da ist.",
            "The calendars have not been loaded yet. That happens in the background once Wi-Fi is up."));
        char *r = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        return r;
    }
    const char *suche = jstr(a, "suche");
    const char *kal = jstr(a, "kalender");
    int kal_idx = -1;
    for (int i = 0; kal[0] && i < CAL_N; i++) if (!strcasecmp(kal, g_cal.name[i])) kal_idx = i;

    time_t from, to;
    const char *title;
    if (suche[0]) {
        from = now;
        to = midnight(now, WINDOW_DAYS + 1);
        title = T("Termine", "Appointments", "Citas", "Rendez-vous", "Appuntamenti");
    } else {
        from = midnight(now, 0);
        int y, mo, d;
        const char *ds = jstr(a, "datum");
        if (sscanf(ds, "%d-%d-%d", &y, &mo, &d) == 3) {
            struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_isdst = -1 };
            from = mktime(&t);
        }
        const cJSON *tg = cJSON_GetObjectItemCaseSensitive(a, "tage");
        int days = cJSON_IsNumber(tg) ? tg->valueint : 1;
        if (days < 1) days = 1;
        if (days > 14) days = 14;
        to = midnight(from + 43200, days);
        if (days == 1 && from == midnight(now, 0)) title = T("Heute", "Today", "Hoy", "Aujourd’hui", "Oggi");
        else if (days == 1 && from == midnight(now, 1)) title = T("Morgen", "Tomorrow", "Mañana", "Demain", "Domani");
        else title = T("Termine", "Appointments", "Citas", "Rendez-vous", "Appuntamenti");
    }

    cJSON *arr = cJSON_AddArrayToObject(o, M("termine", "appointments"));
    char (*items)[96] = heap_caps_calloc(SHOW_MAX, 96, MALLOC_CAP_SPIRAM);
    const char *ip[SHOW_MAX];
    int n = 0, total = 0;
    int limit = suche[0] ? 8 : 30;
    lock();
    for (int i = 0; i < s_n; i++) {
        const cal_event_t *e = &s_ev[i];
        if (e->start >= to) break;
        if (ev_end(e) <= from) continue;
        if (suche[0] && ev_end(e) <= now) continue;
        if (kal_idx >= 0 && e->cal != kal_idx) continue;
        if (suche[0] && !contains(e->title, suche)) continue;
        if (total >= limit) { total++; continue; }
        total++;
        struct tm ts, te;
        localtime_r(&e->start, &ts);
        time_t end = ev_end(e);
        localtime_r(&end, &te);
        char day[24], iso[12], when[32];
        fmt_day(day, sizeof(day), &ts);
        snprintf(iso, sizeof(iso), "%04d-%02d-%02d", ts.tm_year + 1900, ts.tm_mon + 1, ts.tm_mday);
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, M("datum", "date"), iso);
        cJSON_AddStringToObject(x, M("tag", "weekday"), lang_weekday(ts.tm_wday));
        if (e->allday) {
            cJSON_AddBoolToObject(x, M("ganztaegig", "all_day"), true);
            when[0] = 0;
        } else {
            snprintf(when, sizeof(when), "%d:%02d", ts.tm_hour, ts.tm_min);
            char bis[16];
            snprintf(bis, sizeof(bis), "%d:%02d", te.tm_hour, te.tm_min);
            cJSON_AddStringToObject(x, M("beginn", "start"), when);
            if (e->end > e->start) cJSON_AddStringToObject(x, M("ende", "end"), bis);
        }
        cJSON_AddStringToObject(x, M("titel", "title"), e->title);
        if (e->cal < CAL_N && g_cal.name[e->cal][0]) cJSON_AddStringToObject(x, M("kalender", "calendar"), g_cal.name[e->cal]);
        cJSON_AddItemToArray(arr, x);
        if (items && n < SHOW_MAX) {
            bool one_day = !suche[0] && to - from <= 25 * 3600;
            if (one_day) snprintf(items[n], 96, "%s%s%s", when, when[0] ? " " : "", e->title);
            else snprintf(items[n], 96, "%s%s%s %s", day, when[0] ? " " : "", when, e->title);
            ip[n] = items[n];
            n++;
        }
    }
    unlock();
    if (total > limit) cJSON_AddNumberToObject(o, M("weitere", "more"), total - limit);
    if (!total) {
        cJSON_AddStringToObject(o, M("hinweis", "note"), M("Keine passenden Termine.", "No matching appointments."));
        if (items) {
            snprintf(items[0], 96, "%s", T("Keine Termine", "No appointments", "Sin citas", "Aucun rendez-vous", "Nessun appuntamento"));
            ip[0] = items[0];
            n = 1;
        }
    }
    if (items) {
        ui_show_list(title, ip, n);
        *widget = true;
    }
    free(items);
    // Wie aktuell? (alte Daten nach einem Ladefehler)
    if (s_fetched && now - s_fetched > 6 * 3600)
        cJSON_AddNumberToObject(o, M("stand_vor_stunden", "data_age_hours"), (int)((now - s_fetched) / 3600));
    char *r = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return r;
}
