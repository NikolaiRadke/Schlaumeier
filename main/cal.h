#pragma once
// Kalender: bis zu 5 iCal-Adressen (KALENDERn_NAME / KALENDERn_URL in schlaumeier.txt).
// Laedt sie im Hintergrund (beim Start, nach Aenderungen und alle 3 Stunden),
// rechnet wiederkehrende Termine aus und behaelt die naechsten 60 Tage.
// Die Adressen sind geheim: nie ins Log, nie zuruecklesen.
#include <stdbool.h>
#include <time.h>
#include "cJSON.h"

void cal_init(void);                     // Zwischenspeicher laden
void cal_tick(time_t now, bool session); // jede Sekunde: bei Bedarf neu laden
bool cal_busy(void);                     // laedt gerade?
void cal_pause(void);                    // vor einem Gespraech: laufendes Laden abbrechen
bool cal_configured(void);               // ist mindestens eine Adresse eingetragen?
void cal_status(int *n, time_t *fetched);
// Zeilen fuer den Ruhebildschirm ("14:00 Zahnarzt", "Morgen: Gelbe Tonne"), gibt die Anzahl zurueck
int cal_upcoming(time_t now, char lines[][64], int max);

cJSON *cal_tool(void);                   // Werkzeug "termine" (NULL ohne Kalender)
char *cal_tool_run(const cJSON *args, bool *widget);
