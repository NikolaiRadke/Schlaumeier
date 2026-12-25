#pragma once
// Stundenplan fuer Skills: Vergleicht die normale Woche aus den Anweisungen mit den Terminen
// eines Kalenders und macht daraus eine Tabelle und einen fertigen Satz zum Vorlesen.
//   #stundenplan
//   Montag: 08:00-09:30 Deutsch, 09:55 Mathe
//   Dienstag: frei
// Ohne Ende dauert eine Stunde 45 Minuten. Alle anderen Zeilen bleiben unbeachtet.
#include <stdbool.h>
#include <time.h>
#include "ical.h"
#include "table.h"

#define TT_CAL_DAYS  22            // so weit wird ab dem gefragten Tag gelesen
#define TT_CANCELLED "\x01"        // steht bei abgesagten Terminen vor dem Titel (ical_details)

typedef enum {
    TT_NO_CAL,                     // im Skill steht keine Kalenderadresse
    TT_CAL_OK,
    TT_CAL_FAILED,                 // nicht (vollstaendig) geladen: ueber Ausfall ist nichts bekannt
} tt_cal_t;

// Gefragter Tag: "2027-01-07", "7.1.", "7. Januar", "heute", "morgen", "Montag", auch in den
// anderen Sprachen. 1 = day ist gesetzt (Mitternacht), 0 = kein Tag genannt, -1 = nicht verstanden
int tt_day(const char *txt, time_t now, time_t *day);
time_t tt_midnight(time_t t, int days);     // Mitternacht dieses Tages, um days Tage verschoben
// asked: der Tag wurde genannt, sonst wird ab day der naechste Schultag gesucht.
// ev wird sortiert. Ohne Zeilen (t->n == 0) steht alles Noetige in t->say
void tt_build(const char *plan, cal_event_t *ev, int n, tt_cal_t cal, time_t day, bool asked, time_t now, table_t *t);
