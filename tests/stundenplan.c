// Prueft main/timetable.c: normale Woche gegen Kalender (#stundenplan)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "timetable.h"
#include "config.h"

config_t g_cfg;
static int s_bad;
#define DAYS "Montag: 13:00 7.1 D, 13:55 11 K_2\nDienstag: 08:00-09:30 7.1 Ge, 09:30-09:45 Pausenaufsicht\n" \
    "Mittwoch: 9:55 7.1 NK; 10:40 Uhr 11 K_2\nDonnerstag: 08:00-09:30 LaT, 09:55 LaT, 11:55 7.1 D, 12:55 7.1 Po\n" \
    "Freitag: HIER EINTRAGEN, zum Beispiel 8:00 Mathe\nSamstag: frei\n\nMontag ist blau.\n"
static const char *WEEK = "\n" DAYS;

static time_t at(int y, int m, int d, int h, int min)
{
    struct tm t = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = h, .tm_min = min, .tm_isdst = -1 };
    return mktime(&t);
}

static void day(const char *txt, int want, time_t wd)
{
    time_t d = 0, now = at(2026, 12, 25, 16, 0);      // Freitag
    int r = tt_day(txt, now, &d);
    if (r != want || (r > 0 && d != wd)) { printf("Tag \"%s\": %d, %s", txt, r, ctime(&d)); s_bad++; }
}

// Kalender als iCal-Text, je Zeile "TTTTMMTT HHMM HHMM Titel;Ort", "!" davor = abgesagt
static int events(const char *txt, time_t from, cal_event_t *ev)
{
    ical_t *p = ical_new(0, from, tt_midnight(from, TT_CAL_DAYS), ev, 100);
    ical_details(p, TT_CANCELLED);
    char b[400];
    int id = 0;
    for (; *txt; txt += strcspn(txt, "\n"), txt += *txt == '\n') {
        char d[9], a[5], e[5], t[60] = "", o[40] = "";
        bool out = *txt == '!';
        if (sscanf(txt + out, "%8s %4s %4s %59[^;\n];%39[^\n]", d, a, e, t, o) < 4) { s_bad++; continue; }
        int n = !strcmp(a, "0000")
            ? snprintf(b, sizeof(b), "BEGIN:VEVENT\r\nUID:%d\r\nDTSTART;VALUE=DATE:%s\r\nSUMMARY:%s\r\nEND:VEVENT\r\n", id++, d, t)
            : snprintf(b, sizeof(b), "BEGIN:VEVENT\r\nUID:%d\r\nDTSTART:%sT%s00\r\nDTEND:%sT%s00\r\nSUMMARY:%s\r\nLOCATION:%s\r\nSTATUS:%s\r\nEND:VEVENT\r\n",
                       id++, d, a, d, e, t, o, out ? "CANCELLED" : "CONFIRMED");
        ical_feed(p, b, n);
    }
    return ical_finish(p);
}

static void build(int line, const char *plan, const char *cal, const char *ask, time_t now, const char *rows, const char *say)
{
    static cal_event_t ev[100];
    static table_t t;
    char got[2000] = "";
    time_t d = tt_midnight(now, 0);
    int asked = tt_day(ask, now, &d);
    int n = cal && *cal != '?' ? events(cal, d, ev) : 0;
    tt_build(plan, ev, n, !cal ? TT_NO_CAL : *cal == '?' ? TT_CAL_FAILED : TT_CAL_OK, d, asked > 0, now, &t);
    for (int i = 0; i < t.n; i++) { if (i) strcat(got, "\n"); strcat(got, t.row[i]); }
    if (strcmp(got, rows)) { printf("Zeile %d, Tabelle:\n%s\nstatt\n%s\n", line, got, rows); s_bad++; }
    if (strcmp(t.say, say)) { printf("Zeile %d, Satz:\n%s\nstatt\n%s\n", line, t.say, say); s_bad++; }
}
#define BUILD(...) build(__LINE__, __VA_ARGS__)

#define CAL "20270106 0955 1040 7.1 NK;008\n20270106 1040 1125 11 K_2;R1\n20270107 0800 0930 LaT;008\n20270107 0955 1040 LaT;008\n" \
    "20270108 0955 1040 7.1 D;008\n20270112 0800 0930 7.1 Ge;008\n20270114 0800 0930 LaT;008\n20270114 0955 1040 LaT;008\n20270114 1155 1240 7.1 D;008\n20270114 1255 1340 7.1 Po;008\n"

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    strcpy(g_cfg.sprache, "de");
    day("", 0, 0);
    day(NULL, 0, 0);
    day("egal", 0, 0);
    day("die nächste Stunde", 0, 0);
    day("2027-01-07", 1, at(2027, 1, 7, 0, 0));
    day("7.1.", 1, at(2027, 1, 7, 0, 0));
    day("am 07.01.", 1, at(2027, 1, 7, 0, 0));
    day("07.01.2028", 1, at(2028, 1, 7, 0, 0));
    day("Donnerstag, 7. Januar", 1, at(2027, 1, 7, 0, 0));
    day("7 January 2027", 1, at(2027, 1, 7, 0, 0));
    day("7 de enero", 1, at(2027, 1, 7, 0, 0));
    day("3. März", 1, at(2027, 3, 3, 0, 0));
    day("20.12.", 1, at(2026, 12, 20, 0, 0));
    day("31.2.", -1, 0);
    day("7", -1, 0);
    day("heute", 1, at(2026, 12, 25, 0, 0));
    day("Morgen", 1, at(2026, 12, 26, 0, 0));
    day("übermorgen", 1, at(2026, 12, 27, 0, 0));
    day("Montag", 1, at(2026, 12, 28, 0, 0));
    day("nächsten Freitag", 1, at(2026, 12, 25, 0, 0));
    day("Di", 1, at(2026, 12, 29, 0, 0));
    day("giovedì", 1, at(2026, 12, 31, 0, 0));

    time_t now = at(2026, 12, 25, 16, 0);
    // Zwei fehlende Stunden, eine Doppelstunde
    BUILD(WEEK, CAL, "2027-01-07", now, "8:00-9:30|LaT|008\n9:55|LaT|008\n>11:55|7.1 D|fällt aus\n>12:55|7.1 Po|fällt aus",
        "Am Donnerstag, dem 7. Januar, fällt etwas aus: 7.1 D um 11:55 Uhr und 7.1 Po um 12:55 Uhr. Unterricht ist: die Doppelstunde LaT um 8:00 Uhr und LaT um 9:55 Uhr. Schluss ist um 10:40 Uhr.");
    // Mehr als zwei Wochen entfernt
    BUILD(WEEK, CAL, "2027-01-14", now, "8:00-9:30|LaT|008\n9:55|LaT|008\n11:55|7.1 D|008\n12:55|7.1 Po|008",
        "Am Donnerstag, dem 14. Januar, fällt nichts aus. Unterricht ist: die Doppelstunde LaT um 8:00 Uhr, LaT um 9:55 Uhr, 7.1 D um 11:55 Uhr und 7.1 Po um 12:55 Uhr. Schluss ist um 13:40 Uhr.");
    // Ohne Tag: der naechste mit Unterricht
    BUILD(WEEK, CAL, "", now, "9:55|7.1 NK|008\n10:40|11 K_2|R1", "Am Mittwoch, dem 6. Januar, fällt nichts aus. Unterricht ist: 7.1 NK um 9:55 Uhr und 11 K_2 um 10:40 Uhr. Schluss ist um 11:25 Uhr.");
    // Der Schultag laeuft noch, die letzten Stunden fallen aus
    BUILD(WEEK, CAL, "", at(2027, 1, 7, 11, 0), "8:00-9:30|LaT|008\n9:55|LaT|008\n>11:55|7.1 D|fällt aus\n>12:55|7.1 Po|fällt aus",
        "Heute fällt etwas aus: 7.1 D um 11:55 Uhr und 7.1 Po um 12:55 Uhr. Unterricht ist: die Doppelstunde LaT um 8:00 Uhr und LaT um 9:55 Uhr. Schluss ist um 10:40 Uhr.");
    // Aufsicht fehlt im Kalender: kein Ausfall und keine Unterrichtszeit
    BUILD(WEEK, CAL, "2027-01-12", now, "8:00-9:30|7.1 Ge|008\n9:30|Pausenaufsicht|", "Am Dienstag, dem 12. Januar, fällt nichts aus. Unterricht ist: die Doppelstunde 7.1 Ge um 8:00 Uhr. Schluss ist um 9:30 Uhr.");
    // Fuer den Tag steht kein Plan im Skill
    BUILD(WEEK, CAL, "2027-01-08", now, "9:55|7.1 D|008",
        "Am Freitag, dem 8. Januar, ist Unterricht: 7.1 D um 9:55 Uhr. Schluss ist um 10:40 Uhr. Ob etwas ausfällt, weiß ich nicht: Im Skill fehlt der normale Plan für diesen Tag.");
    BUILD(WEEK, CAL, "2027-01-09", now, "", "Am Samstag, dem 9. Januar, ist kein Unterricht.");
    // Ferien
    BUILD(WEEK, CAL "20261231 0000 0000 Weihnachtsferien\n", "2026-12-31", now, "",
        "Am Donnerstag, dem 31. Dezember, steht kein Unterricht im Kalender. Wahrscheinlich ist frei, oder alles fällt aus. Im Kalender steht: Weihnachtsferien.");
    // Der Kalender reicht nicht so weit, ist nicht erreichbar, oder es gibt keinen
    BUILD(WEEK, CAL, "2027-03-01", now, "13:00|7.1 D|\n13:55|11 K_2|",
        "So weit reicht der Kalender noch nicht. Ob etwas ausfällt, weiß ich deshalb nicht. Am Montag, dem 1. März, ist nach dem normalen Plan Unterricht: 7.1 D um 13:00 Uhr und 11 K_2 um 13:55 Uhr. Schluss ist um 14:40 Uhr.");
    BUILD(WEEK, "?", "Montag", now, "13:00|7.1 D|\n13:55|11 K_2|",
        "Den Kalender erreiche ich gerade nicht. Ob etwas ausfällt, weiß ich deshalb nicht. Am Montag, dem 28. Dezember, ist nach dem normalen Plan Unterricht: 7.1 D um 13:00 Uhr und 11 K_2 um 13:55 Uhr. Schluss ist um 14:40 Uhr.");
    BUILD(WEEK, NULL, "", now, "13:00|7.1 D|\n13:55|11 K_2|", "Am Montag, dem 28. Dezember, ist nach dem normalen Plan Unterricht: 7.1 D um 13:00 Uhr und 11 K_2 um 13:55 Uhr. Schluss ist um 14:40 Uhr.");

    // Halbe Doppelstunde, zwei Eintraege im Plan als eine Doppelstunde, Vertretung, Absage im Kalender
    now = at(2027, 1, 3, 12, 0);
    const char *mo = "Montag: 8:00-9:30 Deutsch, 9:55 Mathe, 10:40 Mathe, 11:45-12:30 Bio, 12:35 Sport\n";
    BUILD(mo, "20270104 0800 0845 Deutsch;A1\n20270104 0955 1125 MATHE;A2\n20270104 1145 1230 Musik;A3\n!20270104 1235 1320 Sport;Halle\n", "morgen", now,
        "8:00|Deutsch|A1\n>8:45|Deutsch|fällt aus\n9:55-11:25|MATHE|A2\n>11:45|Musik|A3\n>12:35|Sport|fällt aus",
        "Morgen fällt etwas aus: Deutsch um 8:45 Uhr und Sport um 12:35 Uhr. Geändert: um 11:45 Uhr ist Musik statt Bio. Unterricht ist: Deutsch um 8:00 Uhr und die Doppelstunde MATHE um 9:55 Uhr. Schluss ist um 12:30 Uhr.");
    BUILD(mo, "20270104 0800 0930 Deutsch;A1\n20270104 1145 1230 Bio;A3\n20270104 1235 1320 Sport;Halle\n", "Montag", now,
        "8:00-9:30|Deutsch|A1\n>9:55-11:25|Mathe|fällt aus\n11:45|Bio|A3\n12:35|Sport|Halle",
        "Morgen fällt etwas aus: die Doppelstunde Mathe um 9:55 Uhr. Unterricht ist: die Doppelstunde Deutsch um 8:00 Uhr, Bio um 11:45 Uhr und Sport um 12:35 Uhr. Schluss ist um 13:20 Uhr.");
    // Einzelne Termine hintereinander, Plan ohne Doppelstunde
    BUILD("Mo: 8 Kunst", "20270104 0800 0845 Kunst;A1\n20270104 0850 0935 Kunst;A1\n", "Montag", now, "8:00-9:35|Kunst|A1", "Morgen fällt nichts aus. Unterricht ist: die Doppelstunde Kunst um 8:00 Uhr. Schluss ist um 9:35 Uhr.");
    // Lange Namen: nur der Beginn passt aufs Display
    BUILD("Mo: 8:00-9:30 Mathematik, 9:55 Kunst", "20270104 0800 0930 Mathematik;A 112\n", "Montag", now, "8:00|Mathematik|A 112\n>9:55|Kunst|fällt aus",
        "Morgen fällt etwas aus: Kunst um 9:55 Uhr. Unterricht ist: die Doppelstunde Mathematik um 8:00 Uhr. Schluss ist um 9:30 Uhr.");
    // Ein Tippfehler im Plan darf keinen falschen Schluss geben
    BUILD("Montag: 8:00 Kunst, 25:00 Bio", "20270104 0800 0845 Kunst;A1\n", "Montag", now, "8:00|Kunst|A1",
        "Morgen ist Unterricht: Kunst um 8:00 Uhr. Schluss ist um 8:45 Uhr. Ob etwas ausfällt, weiß ich nicht: Im Skill fehlt der normale Plan für diesen Tag.");
    BUILD("", NULL, "Montag", now, "", "Morgen ist im Skill kein Plan eingetragen.");
    // Alles faellt aus: heute steht nichts mehr da
    BUILD("Montag: 10:00 Kunst\nDienstag: 8:00 Bio", "20270105 0800 0845 Bio;A1\n", "", at(2027, 1, 4, 7, 0), "8:00|Bio|A1",
        "Heute steht nichts mehr im Kalender. Morgen fällt nichts aus. Unterricht ist: Bio um 8:00 Uhr. Schluss ist um 8:45 Uhr.");

    static const char *const EN[] = { "en", "es", "fr", "it" };
    static const char *const SAY[] = {
        "On Thursday, 7 January, something is cancelled: 7.1 D at 11:55 and 7.1 Po at 12:55. Lessons: the double lesson LaT at 8:00 and LaT at 9:55. They end at 10:40.",
        "El jueves, 7 de enero, se cancela algo: 7.1 D a las 11:55 y 7.1 Po a las 12:55. Hay clase de: la clase doble LaT a las 8:00 y LaT a las 9:55. Terminan a las 10:40.",
        "Jeudi 7 janvier, il y a des cours annulés : 7.1 D à 11:55 et 7.1 Po à 12:55. Les cours : le cours double LaT à 8:00 et LaT à 9:55. Ils finissent à 10:40.",
        "Giovedì 7 gennaio qualcosa è annullato: 7.1 D alle 11:55 e 7.1 Po alle 12:55. Le lezioni: la doppia ora LaT alle 8:00 e LaT alle 9:55. Finiscono alle 10:40." };
    static const char *const OUT[] = { "cancelled", "cancelada", "annulé", "annullata" };
    for (int i = 0; i < 4; i++) {
        strcpy(g_cfg.sprache, EN[i]);
        char rows[200];
        snprintf(rows, sizeof(rows), "8:00-9:30|LaT|008\n9:55|LaT|008\n>11:55|7.1 D|%s\n>12:55|7.1 Po|%s", OUT[i], OUT[i]);
        BUILD(WEEK, CAL, "2027-01-07", at(2026, 12, 25, 16, 0), rows, SAY[i]);
    }
    puts(s_bad ? "Fehler gefunden" : "Alles in Ordnung");
    return s_bad != 0;
}
