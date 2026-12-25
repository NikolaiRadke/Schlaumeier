// iCalendar-Leser: VEVENTs mit DTSTART/DTEND/DURATION, SUMMARY, RRULE (DAILY, WEEKLY,
// MONTHLY, YEARLY mit INTERVAL, COUNT, UNTIL, BYDAY, BYMONTHDAY, BYMONTH), EXDATE und
// RECURRENCE-ID. Zeitzonen: "Z" = UTC, alles andere gilt als lokale Zeit des Geraets.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "ical.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define ICAL_ALLOC(n) heap_caps_calloc(1, (n), MALLOC_CAP_SPIRAM)
#else
#define ICAL_ALLOC(n) calloc(1, (n))
#endif

#define LINE_MAX_LEN 2048
#define EXDATE_MAX   24
#define OVR_MAX      64

typedef struct {
    bool in;
    char dtstart[40], dtstart_par[80];
    char dtend[40], dtend_par[80];
    char duration[24];
    char summary[61];
    char place[25];
    char rrule[200];
    char recid[40], recid_par[80];
    int64_t exdate[EXDATE_MAX];
    int n_ex;
    uint32_t uid;
    bool cancelled;
} vevent_t;

struct ical {
    int cal;
    time_t ws, we;
    cal_event_t *out;
    int max, n;
    char *line;            // logische Zeile (mit Fortsetzungszeilen)
    int len;
    bool overflow;
    bool cr;               // letztes Zeichen war \r
    bool at_line_start;    // naechstes Zeichen beginnt eine physische Zeile
    bool have_line;
    vevent_t ev;
    int depth_other;       // in VALARM o. ae.
    struct { uint32_t uid; int64_t t; } ovr[OVR_MAX];
    int n_ovr;
    const char *cancelled;  // ical_details
};

ical_t *ical_new(int cal, time_t win_start, time_t win_end, cal_event_t *out, int max)
{
    ical_t *p = ICAL_ALLOC(sizeof(ical_t));
    if (!p) return NULL;
    p->line = ICAL_ALLOC(LINE_MAX_LEN + 1);
    if (!p->line) { free(p); return NULL; }
    p->cal = cal; p->ws = win_start; p->we = win_end; p->out = out; p->max = max;
    p->at_line_start = true;
    return p;
}

void ical_details(ical_t *p, const char *cancelled)
{
    if (p) p->cancelled = cancelled;
}

// ---- Zeit ----
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int yoe = (int)(y - era * 400);
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int64_t local_epoch(int y, int mo, int d, int h, int mi, int s)
{
    struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = -1 };
    return (int64_t)mktime(&t);
}

// "20261221", "20261221T140000", "20261221T140000Z"
static bool parse_dt(const char *v, const char *par, int64_t *t, bool *allday)
{
    int y, mo, d, h = 0, mi = 0, s = 0;
    while (*v == ' ') v++;
    if (sscanf(v, "%4d%2d%2d", &y, &mo, &d) != 3) return false;
    bool date_only = strlen(v) < 15 || (par && strcasestr(par, "VALUE=DATE") && !strcasestr(par, "VALUE=DATE-TIME"));
    if (!date_only && sscanf(v + 9, "%2d%2d%2d", &h, &mi, &s) != 3) date_only = true;
    if (allday) *allday = date_only;
    if (date_only) { *t = local_epoch(y, mo, d, 0, 0, 0); return true; }
    if (strchr(v, 'Z')) *t = days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
    else *t = local_epoch(y, mo, d, h, mi, s);
    return true;
}

// "PT1H30M", "P1D", "-PT15M"
static int64_t parse_duration(const char *v)
{
    int64_t sign = 1, total = 0, num = 0;
    bool in_time = false;
    for (const char *p = v; *p; p++) {
        if (*p == '-') sign = -1;
        else if (*p == 'T') in_time = true;
        else if (isdigit((unsigned char)*p)) num = num * 10 + (*p - '0');
        else {
            switch (*p) {
                case 'W': total += num * 7 * 86400; break;
                case 'D': total += num * 86400; break;
                case 'H': total += num * 3600; break;
                case 'M': if (in_time) total += num * 60; break;
                case 'S': total += num; break;
            }
            num = 0;
        }
    }
    return sign * total;
}

static uint32_t hash(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; }
    return h ? h : 1;
}

// Kopiert und kuerzt, ohne ein UTF-8-Zeichen zu zerschneiden
static void copy_text(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

// ---- Ausgabe ----
static void emit(ical_t *p, int64_t start, int64_t end, bool allday, bool rule)
{
    if (end <= start) end = start + (allday ? 86400 : 1);
    if (end <= p->ws || start >= p->we) return;
    cal_event_t *e;
    if (p->n < p->max) e = &p->out[p->n++];
    else {
        // voll: den spaetesten Termin ersetzen, wenn dieser frueher liegt
        int late = 0;
        for (int i = 1; i < p->n; i++) if (p->out[i].start > p->out[late].start) late = i;
        if (p->out[late].start <= start) return;
        e = &p->out[late];
    }
    memset(e, 0, sizeof(*e));
    e->start = start; e->end = end; e->allday = allday; e->cal = p->cal; e->uid = p->ev.uid; e->from_rule = rule;
    const char *title = p->ev.summary[0] ? p->ev.summary : "?";
    if (!p->cancelled) { snprintf(e->title, sizeof(e->title), "%s", title); return; }
    char full[160];
    int n = snprintf(full, sizeof(full), "%s%s%s", p->ev.cancelled ? p->cancelled : "", p->ev.cancelled ? ": " : "", title);
    if (p->ev.place[0] && n + strlen(p->ev.place) + 3 < sizeof(e->title))     // sonst lieber ohne Ort
        snprintf(full + n, sizeof(full) - n, " (%s)", p->ev.place);
    copy_text(e->title, sizeof(e->title), full);
}

static bool excluded(ical_t *p, int64_t t)
{
    for (int i = 0; i < p->ev.n_ex; i++) if (p->ev.exdate[i] == t) return true;
    return false;
}

// ---- Wiederholungen ----
typedef struct { int wd; int ord; } byday_t;   // wd 0=So..6=Sa, ord 0 = jeder, 1..5, -1..-5

static int wd_of(const char *s)
{
    static const char *const W[] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
    for (int i = 0; i < 7; i++) if (!strncasecmp(s, W[i], 2)) return i;
    return -1;
}

static int days_in_month(int y, int m)
{
    static const int D[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return D[m - 1];
}

// Wochentag eines Datums (0 = Sonntag)
static int weekday(int y, int m, int d) { return (int)((days_from_civil(y, m, d) % 7 + 11) % 7); }

// n-ter Wochentag im Monat (n<0: von hinten), 0 = gibt es nicht
static int nth_weekday(int y, int m, int wd, int n)
{
    int dim = days_in_month(y, m);
    if (n > 0) {
        int first = weekday(y, m, 1);
        int d = 1 + (wd - first + 7) % 7 + (n - 1) * 7;
        return d <= dim ? d : 0;
    }
    int last = weekday(y, m, dim);
    int d = dim - (last - wd + 7) % 7 + (n + 1) * 7;
    return d >= 1 ? d : 0;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void expand(ical_t *p, int64_t start, int64_t dur, bool allday)
{
    const char *r = p->ev.rrule;
    char freq[10] = "";
    int interval = 1, count = 0;
    int64_t until = 0;
    byday_t byday[14]; int n_byday = 0;
    int bymd[10]; int n_bymd = 0;
    int bymon[12]; int n_bymon = 0;
    char tmp[200];
    snprintf(tmp, sizeof(tmp), "%s", r);
    char *save = NULL;
    for (char *part = strtok_r(tmp, ";", &save); part; part = strtok_r(NULL, ";", &save)) {
        char *eq = strchr(part, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        if (!strcasecmp(part, "FREQ")) snprintf(freq, sizeof(freq), "%s", v);
        else if (!strcasecmp(part, "INTERVAL")) { interval = atoi(v); if (interval < 1) interval = 1; }
        else if (!strcasecmp(part, "COUNT")) count = atoi(v);
        else if (!strcasecmp(part, "UNTIL")) { bool ad; parse_dt(v, NULL, &until, &ad); if (ad) until += 86399; }
        else if (!strcasecmp(part, "BYDAY")) {
            char *s2 = NULL;
            for (char *d = strtok_r(v, ",", &s2); d && n_byday < 14; d = strtok_r(NULL, ",", &s2)) {
                int ord = 0;
                char *q = d;
                if (*q == '+' || *q == '-' || isdigit((unsigned char)*q)) { ord = (int)strtol(q, &q, 10); }
                int wd = wd_of(q);
                if (wd >= 0) byday[n_byday++] = (byday_t){ wd, ord };
            }
        } else if (!strcasecmp(part, "BYMONTHDAY")) {
            char *s2 = NULL;
            for (char *d = strtok_r(v, ",", &s2); d && n_bymd < 10; d = strtok_r(NULL, ",", &s2)) bymd[n_bymd++] = atoi(d);
        } else if (!strcasecmp(part, "BYMONTH")) {
            char *s2 = NULL;
            for (char *d = strtok_r(v, ",", &s2); d && n_bymon < 12; d = strtok_r(NULL, ",", &s2)) bymon[n_bymon++] = atoi(d);
        }
    }
    time_t st = (time_t)start;
    struct tm b;
    localtime_r(&st, &b);
    int by = b.tm_year + 1900, bm = b.tm_mon + 1, bd = b.tm_mday;
    int H = b.tm_hour, Mi = b.tm_min, S = b.tm_sec;
    enum { D, W, M, Y } f;
    if (!strcasecmp(freq, "DAILY")) f = D;
    else if (!strcasecmp(freq, "WEEKLY")) f = W;
    else if (!strcasecmp(freq, "MONTHLY")) f = M;
    else if (!strcasecmp(freq, "YEARLY")) f = Y;
    else { if (!excluded(p, start)) emit(p, start, start + dur, allday, false); return; }

    // Ohne COUNT gleich in die Naehe des Fensters springen
    int64_t k0 = 0;
    if (count <= 0 && p->ws > start) {
        int64_t days = (p->ws - start) / 86400;
        switch (f) {
            case D: k0 = days / interval; break;
            case W: k0 = days / 7 / interval; break;
            case M: k0 = days / 31 / interval; break;
            case Y: k0 = days / 366 / interval; break;
        }
        k0 = k0 > 1 ? k0 - 1 : 0;
    }
    int64_t base_day = days_from_civil(by, bm, bd);
    int occ = 0;
    for (int64_t k = k0; k < k0 + 4000; k++) {
        int cand[40][3]; int nc = 0;   // Datum der Kandidaten dieser Periode
        if (f == D) {
            int64_t dn = base_day + k * interval;
            int64_t t = dn * 86400; time_t tt = (time_t)t; struct tm x; gmtime_r(&tt, &x);
            cand[nc][0] = x.tm_year + 1900; cand[nc][1] = x.tm_mon + 1; cand[nc][2] = x.tm_mday; nc++;
        } else if (f == W) {
            int64_t monday = base_day - (weekday(by, bm, bd) + 6) % 7 + k * 7 * interval;
            int offs[7]; int no = 0;
            if (n_byday) for (int i = 0; i < n_byday; i++) offs[no++] = (byday[i].wd + 6) % 7;
            else offs[no++] = (weekday(by, bm, bd) + 6) % 7;
            qsort(offs, no, sizeof(int), cmp_int);
            for (int i = 0; i < no; i++) {
                if (i && offs[i] == offs[i - 1]) continue;
                time_t tt = (time_t)((monday + offs[i]) * 86400); struct tm x; gmtime_r(&tt, &x);
                cand[nc][0] = x.tm_year + 1900; cand[nc][1] = x.tm_mon + 1; cand[nc][2] = x.tm_mday; nc++;
            }
        } else {
            int y, m;
            int months[12]; int nm = 0;
            if (f == M) {
                int64_t mi = (int64_t)(by * 12 + bm - 1) + k * interval;
                y = (int)(mi / 12); m = (int)(mi % 12) + 1;
                months[nm++] = m;
            } else {
                y = by + (int)(k * interval);
                if (n_bymon) for (int i = 0; i < n_bymon; i++) months[nm++] = bymon[i];
                else months[nm++] = bm;
                qsort(months, nm, sizeof(int), cmp_int);
            }
            for (int mi2 = 0; mi2 < nm; mi2++) {
                m = months[mi2];
                if (m < 1 || m > 12) continue;
                int days[31]; int nd = 0;
                int dim = days_in_month(y, m);
                if (n_byday) {
                    for (int i = 0; i < n_byday; i++) {
                        if (byday[i].ord) { int d = nth_weekday(y, m, byday[i].wd, byday[i].ord); if (d) days[nd++] = d; }
                        else for (int d = 1; d <= dim && nd < 31; d++) if (weekday(y, m, d) == byday[i].wd) days[nd++] = d;
                    }
                } else if (n_bymd) {
                    for (int i = 0; i < n_bymd; i++) {
                        int d = bymd[i] > 0 ? bymd[i] : dim + bymd[i] + 1;
                        if (d >= 1 && d <= dim) days[nd++] = d;
                    }
                } else if (bd <= dim) days[nd++] = bd;
                qsort(days, nd, sizeof(int), cmp_int);
                for (int i = 0; i < nd && nc < 40; i++) {
                    if (i && days[i] == days[i - 1]) continue;
                    cand[nc][0] = y; cand[nc][1] = m; cand[nc][2] = days[i]; nc++;
                }
            }
        }
        bool past_end = false;
        for (int i = 0; i < nc; i++) {
            int64_t t = allday ? local_epoch(cand[i][0], cand[i][1], cand[i][2], 0, 0, 0)
                               : local_epoch(cand[i][0], cand[i][1], cand[i][2], H, Mi, S);
            if (t < start) continue;
            occ++;
            if (count > 0 && occ > count) return;
            if (until && t > until) return;
            if (t >= p->we) { past_end = true; break; }
            if (!excluded(p, t)) emit(p, t, t + dur, allday, true);
        }
        if (past_end) return;
    }
}

// ---- Zeilen ----
static void unescape(char *dst, size_t cap, const char *src)
{
    size_t o = 0;
    for (const char *s = src; *s && o < cap - 1; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            dst[o++] = (*s == 'n' || *s == 'N') ? ' ' : *s;
        } else dst[o++] = *s;
    }
    dst[o] = 0;
    // abgeschnittenes UTF-8-Zeichen am Ende entfernen
    while (o > 0 && ((unsigned char)dst[o - 1] & 0xC0) == 0x80) o--;
    if (o > 0 && ((unsigned char)dst[o - 1] & 0xC0) == 0xC0) {
        int need = ((unsigned char)dst[o - 1] & 0xE0) == 0xC0 ? 2 : ((unsigned char)dst[o - 1] & 0xF0) == 0xE0 ? 3 : 4;
        if ((int)(strlen(dst) - (o - 1)) < need) dst[o - 1] = 0;
    }
}

static void end_event(ical_t *p)
{
    vevent_t *e = &p->ev;
    if (!e->dtstart[0]) return;
    bool drop = e->cancelled && !p->cancelled;
    if (drop && !e->recid[0]) return;
    int64_t start, end = 0;
    bool allday, ad2;
    if (!parse_dt(e->dtstart, e->dtstart_par, &start, &allday)) return;
    if (e->dtend[0] && parse_dt(e->dtend, e->dtend_par, &end, &ad2)) {}
    else if (e->duration[0]) end = start + parse_duration(e->duration);
    else end = start + (allday ? 86400 : 0);
    int64_t dur = end - start;
    if (dur < 0) dur = 0;
    if (e->recid[0]) {
        int64_t rt; bool ad3;
        if (parse_dt(e->recid, e->recid_par, &rt, &ad3) && p->n_ovr < OVR_MAX) {
            p->ovr[p->n_ovr].uid = e->uid;
            p->ovr[p->n_ovr].t = rt;
            p->n_ovr++;
        }
        if (!drop) emit(p, start, start + dur, allday, false);   // abgesagt: ersetzt nur das Vorkommen
        return;
    }
    if (e->rrule[0]) expand(p, start, dur, allday);
    else emit(p, start, start + dur, allday, false);
}

static void add_exdates(ical_t *p, const char *par, char *val)
{
    char *save = NULL;
    for (char *v = strtok_r(val, ",", &save); v && p->ev.n_ex < EXDATE_MAX; v = strtok_r(NULL, ",", &save)) {
        int64_t t; bool ad;
        if (parse_dt(v, par, &t, &ad)) p->ev.exdate[p->ev.n_ex++] = t;
    }
}

static void process_line(ical_t *p, char *l)
{
    // NAME;PARAM=..:WERT  (Doppelpunkte in Anfuehrungszeichen der Parameter beachten)
    char *colon = NULL;
    bool q = false;
    for (char *c = l; *c; c++) {
        if (*c == '"') q = !q;
        else if (*c == ':' && !q) { colon = c; break; }
    }
    if (!colon) return;
    *colon = 0;
    char *val = colon + 1;
    char *par = strchr(l, ';');
    if (par) *par++ = 0;
    const char *name = l;
    if (!strcasecmp(name, "BEGIN")) {
        if (!strcasecmp(val, "VEVENT")) { memset(&p->ev, 0, sizeof(p->ev)); p->ev.in = true; p->depth_other = 0; }
        else if (p->ev.in) p->depth_other++;
        return;
    }
    if (!strcasecmp(name, "END")) {
        if (!strcasecmp(val, "VEVENT") && p->ev.in) { end_event(p); p->ev.in = false; }
        else if (p->ev.in && p->depth_other > 0) p->depth_other--;
        return;
    }
    if (!p->ev.in || p->depth_other) return;
    vevent_t *e = &p->ev;
    if (!strcasecmp(name, "DTSTART")) { snprintf(e->dtstart, sizeof(e->dtstart), "%s", val); snprintf(e->dtstart_par, sizeof(e->dtstart_par), "%s", par ? par : ""); }
    else if (!strcasecmp(name, "DTEND")) { snprintf(e->dtend, sizeof(e->dtend), "%s", val); snprintf(e->dtend_par, sizeof(e->dtend_par), "%s", par ? par : ""); }
    else if (!strcasecmp(name, "DURATION")) snprintf(e->duration, sizeof(e->duration), "%s", val);
    else if (!strcasecmp(name, "SUMMARY")) unescape(e->summary, sizeof(e->summary), val);
    else if (!strcasecmp(name, "LOCATION")) unescape(e->place, sizeof(e->place), val);
    else if (!strcasecmp(name, "RRULE")) snprintf(e->rrule, sizeof(e->rrule), "%s", val);
    else if (!strcasecmp(name, "EXDATE")) add_exdates(p, par, val);
    else if (!strcasecmp(name, "UID")) e->uid = hash(val);
    else if (!strcasecmp(name, "RECURRENCE-ID")) { snprintf(e->recid, sizeof(e->recid), "%s", val); snprintf(e->recid_par, sizeof(e->recid_par), "%s", par ? par : ""); }
    else if (!strcasecmp(name, "STATUS")) e->cancelled = !strcasecmp(val, "CANCELLED");
}

static void flush_line(ical_t *p)
{
    if (p->have_line) {
        p->line[p->len] = 0;
        process_line(p, p->line);
    }
    p->len = 0;
    p->overflow = false;
    p->have_line = false;
}

void ical_feed(ical_t *p, const char *data, size_t n)
{
    if (!p) return;
    for (size_t i = 0; i < n; i++) {
        char c = data[i];
        if (c == '\r') { p->at_line_start = true; continue; }
        if (c == '\n') { p->at_line_start = true; continue; }
        if (p->at_line_start) {
            p->at_line_start = false;
            if (c == ' ' || c == '\t') continue;   // Fortsetzung der vorigen Zeile
            flush_line(p);
            p->have_line = true;
        }
        if (p->len < LINE_MAX_LEN) p->line[p->len++] = c;
        else p->overflow = true;
    }
}

int ical_finish(ical_t *p)
{
    if (!p) return 0;
    flush_line(p);
    // Vorkommen entfernen, die durch einen verschobenen Einzeltermin ersetzt wurden
    int n = 0;
    for (int i = 0; i < p->n; i++) {
        bool drop = false;
        if (p->out[i].from_rule)
            for (int j = 0; j < p->n_ovr; j++)
                if (p->ovr[j].uid == p->out[i].uid && p->ovr[j].t == p->out[i].start) { drop = true; break; }
        if (!drop) p->out[n++] = p->out[i];
    }
    free(p->line);
    free(p);
    return n;
}
