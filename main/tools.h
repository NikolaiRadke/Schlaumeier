#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Werkzeug-Definitionen fuer session.update (cJSON-Array)
cJSON *tools_definitions(void);
// Fuehrt ein Werkzeug aus. Rueckgabe: Ergebnis als Text fuer das Modell (free()).
// *end_session wird true, wenn die Sitzung danach enden soll (z. B. Ruhe).
char *tools_execute(const char *name, const char *args_json, bool *end_session, bool *showed_widget);
void tools_session_begin(void);
bool tools_no_question(void);        // keine_frage gerufen: still beenden

// Jede Sekunde aus der Hauptschleife: Timer und Erinnerungen
// Gibt true zurueck, wenn gerade ein Alarm laeuft.
bool tools_tick(bool session_active);
bool tools_timer_active(void);
bool tools_timer_visible(void);   // laeuft und wird angezeigt
void tools_timer_hide(void);      // weiterlaufen lassen, aber Startbildschirm zeigen
int tools_timer_left(void);       // Sekunden, -1 = kein Timer
bool tools_alarm_active(void);
void tools_alarm_dismiss(void);

// Ruhemodus
bool tools_quiet_active(void);
int tools_quiet_until_hour(void);
void tools_quiet_clear(void);
void tools_quiet_set(int until_hour);   // Ruhe bis zu dieser Stunde

// Abfahrtstafel aus dem Verlauf frisch laden und zeigen (obere Taste)
bool tools_replay_departures(const char *stop, const char *line);
