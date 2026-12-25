#pragma once
// Daten fuer Skills: Die Kopfzeile "Daten:" nennt eine feste Adresse, von dort liest der
// Schlaumeier (nur GET), bevor das Modell die Anweisungen bekommt.
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "cJSON.h"
#include "ical.h"

#define DATA_URL_MAX    300
#define DATA_FIELDS_MAX 160
#define DATA_TEXT_MAX   6000        // so viel bekommt das Modell hoechstens je Adresse
#define DATA_CAL_DAYS   14          // so viele Tage ab heute aus einem Kalender

// Platzhalter fuellen: {datum}, {datum+7}, {jahr}, {monat}, {tag}, {wert} (auch {date}, {year}, {month},
// {day}, {value}). value: was der Nutzer genannt hat. false = unbrauchbar oder zu lang
bool data_url(const char *tpl, const char *value, time_t now, char *out, size_t cap);
bool data_needs_value(const char *tpl);
// Nur die genannten Felder (mit Komma getrennt) behalten, der Aufbau drumherum bleibt. Leer = alles
void data_pick(cJSON *j, const char *fields);
// Ist das der Anfang einer iCal-Datei?
bool data_is_ical(const char *b, size_t n);
// Termine sortieren und als kurzen Text schreiben, ein Tag je Absatz. false = nicht alles passte hinein
bool data_events(cal_event_t *ev, int n, bool de, char *out, size_t cap);
// Nur die Termine eines Kalenders von from bis to (abgesagte mit dem Wort cancelled davor).
// Gibt die Anzahl zurueck, -1 = nicht geladen, kein Kalender oder unvollstaendig
int data_calendar(const char *url, time_t from, time_t to, const char *cancelled, cal_event_t *ev, int max);
// Laden und kuerzen, Kalender (iCal) werden zu einer Terminliste. Haengt "daten" oder "fehler" an o an
void data_fetch(const char *url, const char *fields, cJSON *o);
