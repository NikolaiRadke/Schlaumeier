// Prueft main/plan.c (Zeit:) und main/data.c (Daten:, Felder:, Kalender)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plan.h"
#include "data.h"

static int s_bad;
#define CHECK(x) do { if (!(x)) { printf("Zeile %d: %s\n", __LINE__, #x); s_bad++; } } while (0)

static time_t at(int d, int h, int m, int s)      // Dezember 2026, der 21. ist ein Montag
{
    struct tm t = { .tm_year = 126, .tm_mon = 11, .tm_mday = d, .tm_hour = h, .tm_min = m, .tm_sec = s, .tm_isdst = -1 };
    return mktime(&t);
}

// Plan als Text: Tage als Bitmuster (Sonntag zuerst) und Minute
static void plan(const char *txt, const char *want)
{
    plan_t p;
    char got[200] = "";
    if (plan_parse(txt, &p))
        for (int i = 0; i < p.n; i++) {
            char *e = got + strlen(got);
            if (i) *e++ = ' ';
            for (int d = 0; d < 7; d++) *e++ = p.slot[i].days >> d & 1 ? '1' : '0';
            sprintf(e, "@%d", p.slot[i].min);
        }
    if (strcmp(got, want ? want : "")) { printf("Zeit \"%s\": \"%s\" statt \"%s\"\n", txt, got, want ? want : ""); s_bad++; }
}

static void url(const char *tpl, const char *value, const char *want)
{
    char out[DATA_URL_MAX + 100] = "";
    bool ok = data_url(tpl, value, at(25, 11, 0, 0), out, sizeof(out));
    if (ok != (want != NULL) || (want && strcmp(out, want))) { printf("Adresse %s: %s\n", tpl, ok ? out : "abgelehnt"); s_bad++; }
}

static void pick(const char *json, const char *fields, const char *want)
{
    cJSON *j = cJSON_Parse(json);
    data_pick(j, fields);
    char *out = cJSON_PrintUnformatted(j);
    if (strcmp(out, want)) { printf("Felder %s: %s statt %s\n", fields, out, want); s_bad++; }
    free(out);
    cJSON_Delete(j);
}

// Ein Kalender in kleinen Stuecken, Fenster 25.12. bis 8.1., mit Ort und Absagen
static void cal(const char *body, bool details, size_t cap, bool fits, const char *want)
{
    cal_event_t ev[8];
    char ics[2000], out[1000];
    snprintf(ics, sizeof(ics), "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n%sEND:VCALENDAR\r\n", body);
    CHECK(data_is_ical(ics, strlen(ics)));
    ical_t *p = ical_new(0, at(25, 0, 0, 0), at(39, 0, 0, 0), ev, 8);
    if (details) ical_details(p, "ENTFÄLLT");
    for (size_t i = 0, n = strlen(ics); i < n; i += 7) ical_feed(p, ics + i, n - i < 7 ? n - i : 7);
    int n = ical_finish(p);
    if (data_events(ev, n, true, out, cap) != fits || strcmp(out, want)) { printf("Kalender:\n%s---- statt\n%s----\n", out, want); s_bad++; }
}
#define EV(x) "BEGIN:VEVENT\r\n" x "END:VEVENT\r\n"

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    plan("07:00", "1111111@420");
    plan("täglich 19 Uhr", "1111111@1140");
    plan("Mo-Fr 07:00, Sa 09:30", "0111110@420 0000001@570");
    plan("Mo, Mi und Fr um 7.05 Uhr", "0101010@425");
    plan("Montag – Freitag 7:00", "0111110@420");
    plan("Mon-Fri 07:00; weekend 10:00", "0111110@420 1000001@600");
    plan("Fr-Mo 08:00 20:00", "1100011@480 1100011@1200");
    plan("werktags 06:45", "0111110@405");
    plan("Do 0:00", "0000100@0");
    plan("dienstags 23:59", "0010000@1439");
    plan("", NULL);
    plan("Mo-Fr", NULL);
    plan("07:00 Sa", NULL);
    plan("24:00", NULL);
    plan("7:60", NULL);
    plan("7:5", NULL);
    plan("7:00pm", NULL);
    plan("Mo- 7:00", NULL);
    plan("-", NULL);
    plan("jeden Morgen", NULL);
    plan("1:00 2:00 3:00 4:00 5:00 6:00 7:00", NULL);
    plan("Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo Mo 7:00", NULL);

    plan_t p;
    CHECK(plan_parse("Mo-Fr 07:00", &p));
    CHECK(plan_due(&p, at(25, 6, 59, 59), at(25, 7, 0, 0)));
    CHECK(plan_due(&p, at(25, 6, 59, 59), at(25, 7, 0, 3)));
    CHECK(!plan_due(&p, at(25, 7, 0, 0), at(25, 7, 0, 1)));       // nicht zweimal
    CHECK(!plan_due(&p, at(25, 7, 0, 5), at(25, 7, 1, 0)));
    CHECK(plan_due(&p, at(25, 6, 55, 0), at(25, 7, 4, 0)));        // kurz aufgehalten
    CHECK(!plan_due(&p, at(25, 5, 0, 0), at(25, 7, 30, 0)));       // zu lange her
    CHECK(!plan_due(&p, at(26, 6, 59, 59), at(26, 7, 0, 0)));      // Samstag

    url("https://a.example/x?y=1", NULL, "https://a.example/x?y=1");
    url("https://a.example/{jahr}/{monat}/{tag}", NULL, "https://a.example/2026/12/25");
    url("https://a.example/?von={datum}&bis={date+180}", NULL, "https://a.example/?von=2026-12-25&bis=2027-06-23");
    url("https://a.example/{datum-1}", NULL, "https://a.example/2026-12-24");
    url("https://a.example/{jahr+7}", NULL, "https://a.example/2027");
    url("https://a.example/{wert}", "Grüße & mehr/..", "https://a.example/Gr%C3%BC%C3%9Fe%20%26%20mehr%2F..");
    url("https://a.example/{wert}", NULL, NULL);
    url("https://a.example/{wert}", "", NULL);
    url("https://a.example/{quatsch}", NULL, NULL);
    url("https://a.example/{datum", NULL, NULL);
    url("https://a.example/{datum+}", NULL, NULL);
    url("https://a.example/{datum+99999}", NULL, NULL);
    url("https://a.example/a b", NULL, NULL);
    url("file:///etc/passwd", NULL, NULL);
    url("", NULL, NULL);
    url("webcal://a.example/x.ics", NULL, "https://a.example/x.ics");
    url("WEBCALS://a.example/{jahr}", NULL, "https://a.example/2026");
    url("webcal:a", NULL, NULL);
    url("webcalx://a", NULL, NULL);
    char longv[400];
    memset(longv, 'a', sizeof(longv) - 1);
    longv[sizeof(longv) - 1] = 0;
    url("https://a.example/{wert}", longv, NULL);
    longv[290] = 0;
    memset(longv, ' ', 290);
    url("https://a.example/{value}", longv, NULL);
    CHECK(data_needs_value("https://a/{tag}/{wert}"));
    CHECK(!data_needs_value("https://a/{tag}/wert"));

    pick("[{\"teamName\":\"A\",\"points\":3,\"icon\":\"x\"},{\"teamName\":\"B\",\"points\":1}]", "teamName, points",
         "[{\"teamName\":\"A\",\"points\":3},{\"teamName\":\"B\",\"points\":1}]");
    pick("{\"meta\":{\"id\":1},\"list\":[{\"name\":[{\"text\":\"F\"}],\"id\":2}],\"n\":[1,2]}", "NAME", "{\"list\":[{\"name\":[{\"text\":\"F\"}]}]}");
    pick("{\"a\":1}", "", "{\"a\":1}");
    pick("{\"a\":1}", " , ", "{\"a\":1}");
    pick("{\"a\":1}", "b", "{}");
    pick("[1,2]", "b", "[]");
    pick("7", "b", "7");
    char deep[2100];
    memset(deep, '[', 900);
    memset(deep + 900, ']', 900);
    deep[1800] = 0;
    pick(deep, "b", "[]");

    CHECK(data_is_ical("\xEF\xBB\xBF\r\nbegin:vcalendar\r\n", 22));
    CHECK(!data_is_ical("<html>BEGIN:VCALENDAR", 21));
    CHECK(!data_is_ical("BEGIN:VCAL", 10));
    const char *school =
        EV("DTSTART;TZID=Europe/Berlin:20270104T085000\r\nDTEND;TZID=Europe/Berlin:20270104T093500\r\nSUMMARY:Deutsch\r\nLOCATION:R\\, 12\r\nSTATUS:CANCELLED\r\n")
        EV("DTSTART:20270104T070000Z\r\nDTEND:20270104T074500Z\r\nSUMMARY:Ma\r\n the\r\nLOCATION:A1\r\n")
        EV("DTSTART:20261224T080000\r\nSUMMARY:Gestern\r\n")
        EV("DTSTART;VALUE=DATE:20261223\r\nDTEND;VALUE=DATE:20270103\r\nSUMMARY:Ferien\r\n")
        EV("DTSTART:20261231T200000\r\nDTEND:20270101T020000\r\nSUMMARY:Silvester\r\n")
        EV("DTSTART;VALUE=DATE:20270105\r\nSUMMARY:Papiertonne\r\n");
    const char *list = "Mittwoch 2026-12-23\nganztägig bis 2027-01-02 Ferien\n"
        "\nDonnerstag 2026-12-31\n20:00-2027-01-01 02:00 Silvester\n"
        "\nMontag 2027-01-04\n08:00-08:45 Mathe (A1)\n08:50-09:35 ENTFÄLLT: Deutsch (R, 12)\n"
        "\nDienstag 2027-01-05\nganztägig Papiertonne\n";
    cal(school, true, 1000, true, list);
    cal(school, true, 80, false, "Mittwoch 2026-12-23\nganztägig bis 2027-01-02 Ferien\n");
    cal("", true, 100, true, "");
    // Serie mit einer Absage: im Kalender faellt das Vorkommen weg, fuer Skills steht es dabei
    const char *series =
        EV("UID:a\r\nDTSTART:20261228T100000\r\nDTEND:20261228T110000\r\nRRULE:FREQ=WEEKLY\r\nSUMMARY:Chor\r\n")
        EV("UID:a\r\nRECURRENCE-ID:20270104T100000\r\nDTSTART:20270104T100000\r\nDTEND:20270104T110000\r\nSUMMARY:Chor\r\nSTATUS:CANCELLED\r\n");
    cal(series, false, 1000, true, "Montag 2026-12-28\n10:00-11:00 Chor\n");
    cal(series, true, 1000, true, "Montag 2026-12-28\n10:00-11:00 Chor\n\nMontag 2027-01-04\n10:00-11:00 ENTFÄLLT: Chor\n");
    // Langer Titel: kein halbes Zeichen
    cal(EV("DTSTART:20261228T100000\r\nSUMMARY:aäääääääääääääääääääääääääääääääääääääää\r\nLOCATION:Raum\r\n"), true, 1000, true,
        "Montag 2026-12-28\n10:00 aäääääääääääääääääääääääääääää\n");

    puts(s_bad ? "FEHLER" : "Skills: alles richtig");
    return s_bad != 0;
}
