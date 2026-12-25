#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_attr.h"
#include "timetable.h"
#include "lang.h"

#define LESSON_MIN 45              // ohne Ende im Plan
#define DUTY_MAX   34              // kuerzer ist keine Stunde, sondern zum Beispiel eine Aufsicht
#define GAP_MIN    20              // so viel einer Stunde muss fehlen, damit sie ausfaellt
#define PLAN_MAX   16
#define ROWS_MAX   40

typedef struct { int from, to; char title[48]; } lesson_t;

typedef enum { ROW_OK, ROW_DUTY, ROW_OUT, ROW_CHANGED } state_t;
typedef struct {
    int from, to;                  // Minuten des Tages, from < 0: ganztaegig
    state_t state;
    char title[62], room[62], was[48];      // was: das stand im normalen Plan
} row_t;

// ---- Tage ---------------------------------------------------------------------------
time_t tt_midnight(time_t t, int days)
{
    struct tm d;
    localtime_r(&t, &d);
    d.tm_mday += days;
    d.tm_hour = d.tm_min = d.tm_sec = 0;
    d.tm_isdst = -1;
    return mktime(&d);
}

// Wochentag 0 bis 6 (0 = Sonntag), -1 = keiner. Abkuerzungen aus zwei Buchstaben gelten auf Deutsch
static int weekday_of(const char *w, size_t n)
{
    for (int i = 0; i < 7; i++) {
        if (n == 2 && !strncasecmp(w, lang_weekday_in(LANG_DE, i), 2)) return i;
        for (int l = 0; l < LANG_COUNT; l++) {
            const char *x = lang_weekday_in(l, i);
            if (n == strlen(x) && !strncasecmp(w, x, n)) return i;
        }
    }
    if (n == 9 && !strncasecmp(w, "sonnabend", 9)) return 6;
    return -1;
}

static int month_of(const char *w, size_t n)
{
    for (int l = 0; l < LANG_COUNT; l++)
        for (int i = 0; i < 12; i++) {
            const char *x = lang_month_in(l, i);
            if (n == strlen(x) && !strncasecmp(w, x, n)) return i;
        }
    return -1;
}

// Ohne Jahr (y = 0) zaehlt der naechste solche Tag, kurz zurueckliegende bleiben aber gemeint
static int date(int y, int m, int d, time_t now, time_t *day)
{
    struct tm n;
    localtime_r(&now, &n);
    bool year = y != 0;
    if (!year) y = n.tm_year + 1900;
    else if (y < 100) y += 2000;
    for (;; y++) {
        struct tm t = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_isdst = -1 };
        *day = mktime(&t);
        if (t.tm_mon != m - 1 || t.tm_mday != d) return -1;       // 31.2.
        if (year || *day > now - 60 * 86400) return 1;
    }
}

int tt_day(const char *txt, time_t now, time_t *day)
{
    static const struct { const char *w; int d; } REL[] = {
        { "übermorgen", 2 }, { "Übermorgen", 2 }, { "uebermorgen", 2 }, { "day after tomorrow", 2 }, { "pasado mañana", 2 }, { "après-demain", 2 }, { "dopodomani", 2 },
        { "morgen", 1 }, { "tomorrow", 1 }, { "mañana", 1 }, { "demain", 1 }, { "domani", 1 },
        { "heute", 0 }, { "today", 0 }, { "hoy", 0 }, { "aujourd", 0 }, { "oggi", 0 }, { "gestern", -1 }, { "yesterday", -1 } };
    int y, m, d, used;
    if (!txt) return 0;
    for (const char *p = txt; *p; p++) {
        if (!isdigit((unsigned char)*p) || (p > txt && isdigit((unsigned char)p[-1]))) continue;
        if (sscanf(p, "%4d-%2d-%2d", &y, &m, &d) == 3 && y > 1000 && m >= 1 && m <= 12) return date(y, m, d, now, day);
        used = 0;
        if (sscanf(p, "%2d.%*[ ]%2d.%n", &d, &m, &used) == 2 && used) {}
        else if (sscanf(p, "%2d.%2d.%n", &d, &m, &used) != 2) used = 0;
        if (used && m >= 1 && m <= 12) {
            y = 0;
            sscanf(p + used, " %4d", &y);
            return date(y > 2000 || (y > 25 && y < 100) ? y : 0, m, d, now, day);
        }
        // "7. Januar", "7 January", "7 de enero"
        if (sscanf(p, "%2d%n", &d, &used) == 1) {
            const char *w = p + used;
            w += strspn(w, ". ");
            if (!strncasecmp(w, "de ", 3)) w += 3;
            size_t n = strcspn(w, " .,;");
            if (n && (m = month_of(w, n)) >= 0) {
                y = 0;
                sscanf(w + n, " %4d", &y);
                return date(y > 1000 ? y : 0, m + 1, d, now, day);
            }
        }
    }
    for (const char *p = txt; *p; p++) if (isdigit((unsigned char)*p)) return -1;
    for (size_t i = 0; i < sizeof(REL) / sizeof(REL[0]); i++)
        for (const char *p = txt; *p; p++)
            if (!strncasecmp(p, REL[i].w, strlen(REL[i].w))) { *day = tt_midnight(now, REL[i].d); return 1; }
    struct tm t;
    localtime_r(&now, &t);
    for (const char *p = txt; *p; ) {
        size_t n = strcspn(p, " ,.;");
        int wd = weekday_of(p, n);
        // Zwei Buchstaben nur allein: "so" und "do" stehen sonst auch in Saetzen
        if (wd >= 0 && (n > 2 || !txt[n])) { *day = tt_midnight(now, (wd - t.tm_wday + 7) % 7); return 1; }
        p += n;
        p += strspn(p, " ,.;");
    }
    return 0;
}

// ---- Normale Woche ------------------------------------------------------------------
static const char *skip(const char *p) { while (*p == ' ' || *p == '\t') p++; return p; }

// "8", "8:05", "08.05" am Anfang -> Minute des Tages. -1 = keine Uhrzeit
static int clock_at(const char **s)
{
    const char *p = *s;
    int h = 0, m = 0, n = 0;
    while (isdigit((unsigned char)*p) && n < 3) { h = h * 10 + *p++ - '0'; n++; }
    if (!n || n > 2 || h > 24) return -1;
    if (*p == ':' || *p == '.') {
        if (!isdigit((unsigned char)p[1]) || !isdigit((unsigned char)p[2]) || isdigit((unsigned char)p[3])) return -1;
        m = (p[1] - '0') * 10 + p[2] - '0';
        p += 3;
    }
    if (m > 59 || (*p && !strchr(" \t-", *p) && strncmp(p, "–", 3))) return -1;
    *s = p;
    return h * 60 + m;
}

static const char *skip_word(const char *p, const char *w)
{
    size_t n = strlen(w);
    p = skip(p);
    return !strncasecmp(p, w, n) && (!p[n] || p[n] == ' ') ? skip(p + n) : p;
}

static void copy(char *dst, size_t cap, const char *src, size_t n)
{
    while (n && isspace((unsigned char)src[n - 1])) n--;
    if (n > cap - 1) { n = cap - 1; while (n && ((unsigned char)src[n] & 0xC0) == 0x80) n--; }
    memcpy(dst, src, n);
    dst[n] = 0;
    for (char *c = dst; *c; c++) if (*c == '|') *c = '/';
}

// Eine Stunde, zum Beispiel "08:00-09:30 Deutsch" oder "9:55 Uhr Mathe"
static bool lesson(const char *p, size_t len, lesson_t *l)
{
    char buf[120];
    copy(buf, sizeof(buf), p, len);
    const char *s = skip(buf);
    l->from = clock_at(&s);
    if (l->from < 0) return false;
    s = skip_word(s, "Uhr");
    const char *e = s;
    if (*e == '-') e++;
    else if (!strncmp(e, "–", 3)) e += 3;
    else if (!strncasecmp(e, "bis ", 4)) e += 4;
    else e = NULL;
    l->to = -1;
    if (e) {
        e = skip(e);
        l->to = clock_at(&e);
        if (l->to < 0) return false;
        s = skip_word(e, "Uhr");
    }
    if (l->to <= l->from) l->to = l->from + LESSON_MIN;
    copy(l->title, sizeof(l->title), s, strlen(s));
    return l->title[0] != 0;
}

static int by_from(const void *a, const void *b) { return ((const lesson_t *)a)->from - ((const lesson_t *)b)->from; }

// Stunden eines Wochentags, -1 = dazu ist kein Plan eingetragen
static int plan_day(const char *txt, int wday, lesson_t *out)
{
    static const char *const FREE[] = { "frei", "free", "libre", "libero", "-", NULL };
    while (*txt) {
        size_t len = strcspn(txt, "\r\n");
        const char *p = txt, *end = txt + len;
        txt = end + strspn(end, "\r\n");
        while (p < end && strchr(" \t-*", *p)) p++;
        const char *col = memchr(p, ':', end - p);
        if (!col) continue;
        const char *w = col;
        while (w > p && w[-1] == ' ') w--;
        if (weekday_of(p, w - p) != wday) continue;
        int n = 0;
        bool bad = false;
        for (p = col + 1; p < end; ) {
            size_t l = strcspn(p, ",;\r\n");
            char word[8];
            const char *a = skip(p);
            copy(word, sizeof(word), a, a < p + l ? (size_t)(p + l - a) : 0);
            bool empty = !word[0];
            for (int i = 0; FREE[i]; i++) empty |= !strcasecmp(word, FREE[i]);
            if (!empty) {
                if (n < PLAN_MAX && lesson(p, l, &out[n])) n++;
                else bad = true;
            }
            p += l + 1;
            if (empty && word[0] && !n && p >= end) return 0;      // "Freitag: frei"
        }
        // Lieber gar kein Plan als einer, in dem unbemerkt eine Stunde fehlt
        if (bad || !n) return -1;
        qsort(out, n, sizeof(*out), by_from);
        return n;
    }
    return -1;
}

// ---- Vergleich ----------------------------------------------------------------------
// Nur Buchstaben und Ziffern, klein: "7.1 D" und "7.1D" sind dasselbe
static void squeeze(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s && n < cap - 1; s++)
        if (isalnum((unsigned char)*s) || (unsigned char)*s >= 0x80) out[n++] = tolower((unsigned char)*s);
    out[n] = 0;
}

static bool same(const char *a, const char *b)
{
    char x[64], y[64];
    squeeze(a, x, sizeof(x));
    squeeze(b, y, sizeof(y));
    if (!strcmp(x, y)) return true;
    const char *s = strlen(x) < strlen(y) ? x : y, *l = s == x ? y : x;
    return strlen(s) >= 2 && strstr(l, s);
}

static int overlap(int a, int b, int c, int d)
{
    int from = a > c ? a : c, to = b < d ? b : d;
    return to > from ? to - from : 0;
}

static int row_order(const void *a, const void *b)
{
    const row_t *x = a, *y = b;
    return x->from != y->from ? x->from - y->from : x->to - y->to;
}

static int ev_order(const void *a, const void *b)
{
    const cal_event_t *x = a, *y = b;
    return x->start < y->start ? -1 : x->start > y->start;
}

static row_t *add(row_t *r, int *n, int from, int to, state_t st, const char *title)
{
    if (*n == ROWS_MAX) return NULL;
    row_t *x = &r[(*n)++];
    memset(x, 0, sizeof(*x));
    x->from = from;
    x->to = to;
    x->state = st;
    copy(x->title, sizeof(x->title), title, strlen(title));
    return x;
}

static int minute(time_t t)
{
    struct tm d;
    localtime_r(&t, &d);
    return d.tm_hour * 60 + d.tm_min;
}

// Termine dieses Tages als Zeilen, der Ort kommt aus der Klammer am Ende des Titels
static int day_rows(const cal_event_t *ev, int n, time_t day, row_t *r)
{
    time_t next = tt_midnight(day, 1);
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (ev[i].allday ? ev[i].start >= next || ev[i].end <= day : ev[i].start < day || ev[i].start >= next) continue;
        int from = -1, to = -1;
        if (!ev[i].allday) {
            from = minute(ev[i].start);
            to = ev[i].end >= next ? 24 * 60 : minute(ev[i].end);
            if (to <= from) to = from + LESSON_MIN;
        }
        const char *t = ev[i].title;
        bool out = !strncmp(t, TT_CANCELLED ": ", 3);
        if (out && from < 0) continue;
        row_t *x = add(r, &k, from, to, out ? ROW_OUT : from >= 0 && to - from <= DUTY_MAX ? ROW_DUTY : ROW_OK, out ? t + 3 : t);
        if (!x) break;
        size_t l = strlen(x->title);
        char *b = l && x->title[l - 1] == ')' ? strstr(x->title, " (") : NULL;
        for (char *c = b; c && (c = strstr(c + 1, " (")); ) b = c;
        if (b && b > x->title) { copy(x->room, sizeof(x->room), b + 2, strlen(b + 2) - 1); *b = 0; }
    }
    return k;
}

// Was der normale Plan verlangt, aber nicht im Kalender steht, kommt als Zeile dazu
static int compare(const lesson_t *p, int np, row_t *r, int n)
{
    int ne = n;
    for (int i = 0; i < np; i++) {
        bool duty = p[i].to - p[i].from <= DUTY_MAX, listed = false;
        int gap = -1;              // Beginn des Stuecks, das nicht im Kalender steht
        row_t *swap = NULL;
        for (int m = p[i].from; m <= p[i].to; m++) {
            bool in = m == p[i].to;
            for (int e = 0; e < ne && !in; e++)
                if (r[e].state != ROW_OUT && m >= r[e].from && m < r[e].to && same(p[i].title, r[e].title)) in = listed = true;
            for (int e = 0; e < ne && !in; e++) {
                if (r[e].state == ROW_OUT || m < r[e].from || m >= r[e].to) continue;
                // Gehoert der Termin zu einer anderen Stunde im Plan, ist er kein Ersatz
                bool other = false;
                for (int k = 0; k < np && !other; k++)
                    other = overlap(p[k].from, p[k].to, r[e].from, r[e].to) && same(p[k].title, r[e].title);
                if (!other && !duty && overlap(p[i].from, p[i].to, r[e].from, r[e].to) >= GAP_MIN) { in = true; swap = &r[e]; }
            }
            if (!in && gap < 0) gap = m;
            if (!in || gap < 0) continue;
            // Bei einer Aufsicht ist nicht bekannt, ob sie im Kalender stehen muesste
            if (!duty && m - gap >= GAP_MIN) {
                bool known = false;
                for (int e = 0; e < ne && !known; e++)
                    known = r[e].state == ROW_OUT && overlap(gap, m, r[e].from, r[e].to) && same(p[i].title, r[e].title);
                if (!known) add(r, &n, gap, m, ROW_OUT, p[i].title);
            }
            gap = -1;
        }
        if (duty && !listed) add(r, &n, p[i].from, p[i].to, ROW_DUTY, p[i].title);
        if (swap && !swap->was[0]) { swap->state = ROW_CHANGED; strcpy(swap->was, p[i].title); }
    }
    return n;
}

// Zwei einzelne Stunden hintereinander sind eine Doppelstunde
static int merge(row_t *r, int n)
{
    qsort(r, n, sizeof(*r), row_order);
    int o = 0;
    for (int i = 0; i < n; i++) {
        row_t *l = o ? &r[o - 1] : NULL;
        if (l && l->from >= 0 && l->state == r[i].state && r[i].from >= l->to && r[i].from - l->to <= 5
            && !strcmp(l->title, r[i].title) && !strcmp(l->room, r[i].room) && !strcmp(l->was, r[i].was)) { l->to = r[i].to; continue; }
        if (o != i) r[o] = r[i];
        o++;
    }
    return o;
}

// ---- Text ---------------------------------------------------------------------------
// Haengt nur an, was ganz hineinpasst
static bool put(char *b, size_t cap, const char *s)
{
    size_t n = strlen(b), l = strlen(s);
    if (n + l >= cap) return false;
    memcpy(b + n, s, l + 1);
    return true;
}

static const char *hm(int m, char out[8])
{
    snprintf(out, 8, "%d:%02d", (m / 60) % 100, m % 60);
    return out;
}

// "Heute", "Morgen" oder "Am Donnerstag, dem 7. Januar,"
static void day_words(time_t day, time_t now, char *out, size_t cap)
{
    if (day == tt_midnight(now, 0)) { snprintf(out, cap, "%s", T("Heute", "Today", "Hoy", "Aujourd’hui", "Oggi")); return; }
    if (day == tt_midnight(now, 1)) { snprintf(out, cap, "%s", T("Morgen", "Tomorrow", "Mañana", "Demain", "Domani")); return; }
    struct tm d;
    localtime_r(&day, &d);
    const char *w = lang_weekday(d.tm_wday), *m = lang_month(d.tm_mon);
    switch (lang()) {
        case LANG_EN: snprintf(out, cap, "On %s, %d %s,", w, d.tm_mday, m); break;
        case LANG_ES: snprintf(out, cap, "El %s, %d de %s,", w, d.tm_mday, m); break;
        case LANG_DE: snprintf(out, cap, "Am %s, dem %d. %s,", w, d.tm_mday, m); break;
        default: snprintf(out, cap, "%s %d %s", w, d.tm_mday, m); if (out[0] >= 'a') out[0] -= 32; break;
    }
}

static void item(const row_t *r, char *out, size_t cap)
{
    char a[8];
    hm(r->from, a);
    int len = r->to - r->from;
    bool two = len >= 80 && len <= 100;
    if (r->state == ROW_CHANGED)
        snprintf(out, cap, T("um %s Uhr ist %s statt %s", "at %s there is %s instead of %s", "a las %s hay %s en lugar de %s",
                             "à %s, c’est %s au lieu de %s", "alle %s c’è %s invece di %s"), a, r->title, r->was);
    else
        snprintf(out, cap, two ? T("die Doppelstunde %s um %s Uhr", "the double lesson %s at %s", "la clase doble %s a las %s", "le cours double %s à %s", "la doppia ora %s alle %s")
                               : T("%s um %s Uhr", "%s at %s", "%s a las %s", "%s à %s", "%s alle %s"), r->title, a);
}

// Alle Zeilen mit diesem Zustand: "a, b und c"
static int items(const row_t *r, int n, state_t st, char *b, size_t cap)
{
    int all = 0, k = 0;
    for (int i = 0; i < n; i++) all += r[i].state == st && r[i].from >= 0;
    for (int i = 0; i < n; i++) {
        if (r[i].state != st || r[i].from < 0) continue;
        char one[200];
        item(&r[i], one, sizeof(one));
        if (k && !put(b, cap, k == all - 1 ? T(" und ", " and ", " y ", " et ", " e ") : ", ")) break;
        put(b, cap, one);
        k++;
    }
    return all;
}

void tt_build(const char *plan, cal_event_t *ev, int n, tt_cal_t cal, time_t day, bool asked, time_t now, table_t *t)
{
    // Zu gross fuer den Stapel. Es laeuft immer nur ein Werkzeug
    static EXT_RAM_BSS_ATTR row_t r[ROWS_MAX];
    static EXT_RAM_BSS_ATTR lesson_t p[PLAN_MAX];
    memset(t, 0, sizeof(*t));
    if (cal != TT_CAL_OK) n = 0;
    qsort(ev, n, sizeof(*ev), ev_order);

    // Ohne Frage nach einem Tag: heute, solange noch etwas kommt, sonst der naechste Schultag
    bool skipped = false;
    if (!asked) {
        time_t today = day;
        int late = minute(now), found = 0;
        for (int d = 0; d < TT_CAL_DAYS && !found; d++) {
            time_t x = tt_midnight(today, d);
            struct tm wd;
            localtime_r(&x, &wd);
            int k = day_rows(ev, n, x, r), np = plan_day(plan, wd.tm_wday, p), left = 0, held = 0, open = 0;
            for (int i = 0; i < k; i++) if (r[i].from >= 0) { held++; left += d || r[i].to > late; }
            for (int i = 0; i < np; i++) open += p[i].to - p[i].from > DUTY_MAX && (d || p[i].to > late);
            found = cal == TT_CAL_OK ? left || (held && open) : open;
            if (found) day = x;
            else if (!d && open) skipped = true;       // im Plan steht etwas, im Kalender nicht
        }
        if (!found || day == today) skipped = false;
    }

    struct tm d;
    localtime_r(&day, &d);
    char date[64], a[8], b[8], buf[200];
    lang_date(date, sizeof(date), d.tm_wday, d.tm_mday, d.tm_mon);
    snprintf(t->title, sizeof(t->title), "%s %d.%d.", lang_weekday(d.tm_wday), d.tm_mday, d.tm_mon + 1);
    if (lang() != LANG_DE) snprintf(t->title, sizeof(t->title), "%s %d/%d", lang_weekday(d.tm_wday), d.tm_mday, d.tm_mon + 1);
    if (t->title[0] >= 'a' && t->title[0] <= 'z') t->title[0] -= 32;
    day_words(day, now, date, sizeof(date));

    int np = plan_day(plan, d.tm_wday, p), k = day_rows(ev, n, day, r), held = 0;
    for (int i = 0; i < k; i++) held += r[i].from >= 0;
    bool later = false;                                // reicht der Kalender bis zu diesem Tag?
    for (int i = 0; i < n; i++) later |= ev[i].start >= day;
    int real = 0;
    for (int i = 0; i < np; i++) real += p[i].to - p[i].from > DUTY_MAX;
    char *say = t->say;
    const size_t cap = sizeof(t->say);
    if (skipped)
        put(say, cap, T("Heute steht nichts mehr im Kalender. ", "There is nothing more in the calendar today. ", "Hoy no hay nada más en el calendario. ",
                        "Aujourd’hui, il n’y a plus rien dans le calendrier. ", "Oggi non c’è più niente nel calendario. "));

    bool plan_only = cal != TT_CAL_OK || (!held && !later && real);
    if (plan_only) {
        k = 0;
        for (int i = 0; i < np; i++) add(r, &k, p[i].from, p[i].to, p[i].to - p[i].from <= DUTY_MAX ? ROW_DUTY : ROW_OK, p[i].title);
        if (cal == TT_CAL_FAILED)
            put(say, cap, T("Den Kalender erreiche ich gerade nicht. Ob etwas ausfällt, weiß ich deshalb nicht. ",
                            "I can’t reach the calendar right now, so I don’t know if anything is cancelled. ",
                            "Ahora no puedo acceder al calendario, así que no sé si se cancela algo. ",
                            "Je n’arrive pas à joindre le calendrier, je ne sais donc pas si un cours est annulé. ",
                            "Ora non riesco a raggiungere il calendario, quindi non so se qualcosa è annullato. "));
        else if (cal == TT_CAL_OK)
            put(say, cap, T("So weit reicht der Kalender noch nicht. Ob etwas ausfällt, weiß ich deshalb nicht. ",
                            "The calendar doesn’t go that far yet, so I don’t know if anything is cancelled. ",
                            "El calendario aún no llega tan lejos, así que no sé si se cancela algo. ",
                            "Le calendrier ne va pas encore si loin, je ne sais donc pas si un cours est annulé. ",
                            "Il calendario non arriva ancora così avanti, quindi non so se qualcosa è annullato. "));
    } else if (!held) {
        // Ferien oder schulfrei. Ganztaegige Eintraege sagen vielleicht, warum
        const char *why = k ? r[0].title : NULL;
        snprintf(buf, sizeof(buf), real
            ? T("%s steht kein Unterricht im Kalender. Wahrscheinlich ist frei, oder alles fällt aus.", "%s there are no lessons in the calendar. It is probably a day off, or everything is cancelled.",
                "%s no hay clases en el calendario. Probablemente es un día libre o se cancela todo.", "%s, il n’y a pas de cours dans le calendrier. C’est sans doute un jour libre, ou tout est annulé.",
                "%s non ci sono lezioni nel calendario. Probabilmente è un giorno libero, oppure è tutto annullato.")
            : T("%s ist kein Unterricht.", "%s there are no lessons.", "%s no hay clases.", "%s, il n’y a pas de cours.", "%s non ci sono lezioni."), date);
        put(say, cap, buf);
        if (why) {
            snprintf(buf, sizeof(buf), T(" Im Kalender steht: %s.", " The calendar says: %s.", " En el calendario pone: %s.", " Le calendrier indique : %s.", " Nel calendario c’è scritto: %s."), why);
            put(say, cap, buf);
        }
        return;
    } else if (np > 0) {
        k = compare(p, np, r, k);
    }
    k = merge(r, k);

    // Bei langen Namen steht nur der Beginn da, sonst wuerde die Uhrzeit abgeschnitten
    size_t wide = 0, wide_r = 0;
    for (int i = 0; i < k; i++) {
        size_t l = strlen(r[i].title), q = r[i].state == ROW_OUT ? 9 : strlen(r[i].room);
        if (r[i].from >= 0 && l > wide) wide = l;
        if (r[i].from >= 0 && q > wide_r) wide_r = q;
    }
    bool ends = wide + wide_r <= 18;

    int from = -1, to = -1, out = 0, changed = 0;
    for (int i = 0; i < k; i++) {
        row_t *x = &r[i];
        out += x->state == ROW_OUT;
        changed += x->state == ROW_CHANGED;
        if (x->from >= 0 && (x->state == ROW_OK || x->state == ROW_CHANGED)) {
            if (from < 0) from = x->from;
            if (x->to > to) to = x->to;
        }
        if (t->n == TABLE_ROWS) continue;
        char *row = t->row[t->n++];
        size_t rc = sizeof(t->row[0]);
        const char *right = x->state == ROW_OUT ? T("fällt aus", "cancelled", "cancelada", "annulé", "annullata") : x->room;
        if (x->from < 0) snprintf(row, rc, "%s|", x->title);
        else if (ends && x->to - x->from > 50) snprintf(row, rc, "%s-%s|%s|%s", hm(x->from, a), hm(x->to, b), x->title, right);
        else snprintf(row, rc, "%s|%s|%s", hm(x->from, a), x->title, right);
        if (x->state == ROW_OUT || x->state == ROW_CHANGED) {
            memmove(row + 1, row, strnlen(row, rc - 2) + 1);
            row[0] = '>';
            row[rc - 1] = 0;
        }
    }

    if (out) {
        snprintf(buf, sizeof(buf), T("%s fällt etwas aus: ", "%s something is cancelled: ", "%s se cancela algo: ", "%s, il y a des cours annulés : ", "%s qualcosa è annullato: "), date);
        put(say, cap, buf);
        items(r, k, ROW_OUT, say, cap / 2);           // danach soll noch der Unterricht hineinpassen
        put(say, cap, ". ");
    } else if (!plan_only && np >= 0 && !changed) {
        snprintf(buf, sizeof(buf), T("%s fällt nichts aus. ", "%s nothing is cancelled. ", "%s no se cancela nada. ", "%s, aucun cours n’est annulé. ", "%s non è annullato niente. "), date);
        put(say, cap, buf);
    }
    if (changed) {
        snprintf(buf, sizeof(buf), "%s: ", T("Geändert", "Changed", "Cambios", "Changements", "Cambiamenti"));
        if (!out) { put(say, cap, date); if (say[strlen(say) - 1] == ',') say[strlen(say) - 1] = 0; put(say, cap, ": "); }
        else put(say, cap, buf);
        items(r, k, ROW_CHANGED, say, cap / 2 + 100);
        put(say, cap, ". ");
    }
    bool named = out || changed || (!plan_only && np >= 0);        // der Tag ist schon genannt
    if (from >= 0) {
        bool list = false;                             // Geaendertes ist schon genannt
        for (int i = 0; i < k; i++) list |= r[i].state == ROW_OK && r[i].from >= 0;
        if (list && named)
            put(say, cap, T("Unterricht ist: ", "Lessons: ", "Hay clase de: ", "Les cours : ", "Le lezioni: "));
        else if (list) {
            snprintf(buf, sizeof(buf), plan_only
                ? T("%s ist nach dem normalen Plan Unterricht: ", "%s the normal plan has these lessons: ", "%s, según el horario normal, hay clase de: ",
                    "%s, selon l’emploi du temps normal, les cours sont : ", "%s, secondo l’orario normale, le lezioni sono: ")
                : T("%s ist Unterricht: ", "%s the lessons are: ", "%s hay clase de: ", "%s, les cours sont : ", "%s le lezioni sono: "), date);
            put(say, cap, buf);
        }
        if (list) {
            items(r, k, ROW_OK, say, cap - 60);
            put(say, cap, ". ");
        }
        snprintf(buf, sizeof(buf), T("Schluss ist um %s Uhr.", "They end at %s.", "Terminan a las %s.", "Ils finissent à %s.", "Finiscono alle %s."), hm(to, a));
        put(say, cap, buf);
    } else if (out) {
        put(say, cap, T("Sonst ist kein Unterricht.", "There are no other lessons.", "No hay más clases.", "Il n’y a pas d’autre cours.", "Non ci sono altre lezioni."));
    } else if (plan_only) {
        snprintf(buf, sizeof(buf), np < 0
            ? T("%s ist im Skill kein Plan eingetragen.", "%s the skill has no plan.", "%s la habilidad no tiene ningún horario.", "%s, la compétence n’a pas d’emploi du temps.", "%s la skill non ha nessun orario.")
            : T("%s ist nach dem normalen Plan kein Unterricht.", "%s the normal plan has no lessons.", "%s, según el horario normal, no hay clases.",
                "%s, selon l’emploi du temps normal, il n’y a pas de cours.", "%s, secondo l’orario normale, non ci sono lezioni."), date);
        put(say, cap, buf);
    }
    if (!plan_only && np < 0)
        put(say, cap, T(" Ob etwas ausfällt, weiß ich nicht: Im Skill fehlt der normale Plan für diesen Tag.", " I don’t know if anything is cancelled: the skill has no normal plan for this day.",
                        " No sé si se cancela algo: en la habilidad falta el horario normal de este día.", " Je ne sais pas si un cours est annulé : il manque l’emploi du temps normal de ce jour.",
                        " Non so se qualcosa è annullato: nella skill manca l’orario normale di questo giorno."));
    size_t l = strlen(say);
    while (l && say[l - 1] == ' ') say[--l] = 0;
}
