#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "plan.h"

#define DAILY    0x7F
#define WEEKEND  0x41
#define WEEKDAYS (DAILY & ~WEEKEND)

// Wochentag 0 bis 6 (0 = Sonntag), auch abgekuerzt ab zwei Buchstaben. -1 = keiner
static int day_of(const char *w, size_t n)
{
    static const char *const DE[] = { "sonntags", "montags", "dienstags", "mittwochs", "donnerstags", "freitags", "samstags" };
    static const char *const EN[] = { "sundays", "mondays", "tuesdays", "wednesdays", "thursdays", "fridays", "saturdays" };
    for (int i = 0; n >= 2 && i < 7; i++)
        if (!strncasecmp(w, DE[i], n) || !strncasecmp(w, EN[i], n)) return i;
    return -1;
}

static bool is_word(const char *w, const char *const *list)
{
    for (; *list; list++) if (!strcasecmp(w, *list)) return true;
    return false;
}

// Ein Tag, ein Bereich wie "Mo-Fr" oder ein Wort fuer mehrere Tage. 0 = nichts davon
static uint8_t days_of(const char *w)
{
    static const char *const ALL[] = { "täglich", "taeglich", "daily", "everyday", NULL };
    static const char *const WORK[] = { "werktags", "wochentags", "weekdays", NULL };
    static const char *const END[] = { "wochenende", "wochenends", "weekend", "weekends", NULL };
    if (is_word(w, ALL)) return DAILY;
    if (is_word(w, WORK)) return WEEKDAYS;
    if (is_word(w, END)) return WEEKEND;
    const char *dash = strchr(w, '-');
    int a = day_of(w, dash ? (size_t)(dash - w) : strlen(w));
    if (a < 0) return 0;
    if (!dash) return 1 << a;
    int b = day_of(dash + 1, strlen(dash + 1));
    if (b < 0) return 0;
    uint8_t d = 1 << a;
    while (a != b) { a = (a + 1) % 7; d |= 1 << a; }
    return d;
}

// "7", "7:05", "07.05" -> Minute des Tages, -1 = keine Uhrzeit
static int minute_of(const char *w)
{
    char *e;
    if (!isdigit((unsigned char)*w)) return -1;
    long h = strtol(w, &e, 10), m = 0;
    if (*e == ':' || *e == '.') {
        if (!isdigit((unsigned char)e[1]) || !isdigit((unsigned char)e[2]) || e[3]) return -1;
        m = strtol(e + 1, &e, 10);
    }
    return *e || h > 23 || m > 59 ? -1 : (int)(h * 60 + m);
}

bool plan_parse(const char *txt, plan_t *p)
{
    static const char *const SKIP[] = { "uhr", "und", "um", "and", "at", NULL };
    memset(p, 0, sizeof(*p));
    // Kommas zu Leerzeichen, langer Strich zu "-", Leerzeichen um "-" weg
    char buf[128];
    size_t n = 0;
    for (const char *s = txt; *s; s++) {
        char c = *s;
        if (!strncmp(s, "–", 3)) { c = '-'; s += 2; }
        if (c == ',' || c == ';' || isspace((unsigned char)c)) c = ' ';
        if (c == '-') while (n && buf[n - 1] == ' ') n--;
        if (c == ' ' && n && buf[n - 1] == '-') continue;
        if (n >= sizeof(buf) - 1) return false;
        buf[n++] = c;
    }
    buf[n] = 0;
    uint8_t days = 0;
    bool used = false;           // die Tage haben schon eine Uhrzeit, der naechste Tag faengt neu an
    char *save = NULL;
    for (char *w = strtok_r(buf, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        int min = minute_of(w);
        if (min >= 0) {
            if (p->n == PLAN_SLOTS) return false;
            p->slot[p->n++] = (plan_slot_t){ .days = days ? days : DAILY, .min = min };
            used = true;
            continue;
        }
        if (is_word(w, SKIP)) continue;
        uint8_t d = days_of(w);
        if (!d) return false;
        days = used ? d : days | d;
        used = false;
    }
    return p->n && (used || !days);     // am Ende keine Tage ohne Uhrzeit
}

bool plan_due(const plan_t *p, time_t from, time_t to)
{
    if (to - from > 600) from = to - 600;
    for (time_t m = to - to % 60; m > from; m -= 60) {
        struct tm t;
        localtime_r(&m, &t);
        for (int i = 0; i < p->n; i++)
            if (p->slot[i].min == t.tm_hour * 60 + t.tm_min && (p->slot[i].days >> t.tm_wday & 1)) return true;
    }
    return false;
}
