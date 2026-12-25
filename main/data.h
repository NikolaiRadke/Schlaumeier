#pragma once
// Daten fuer Skills: Die Kopfzeile "Daten:" nennt eine feste Adresse, von dort liest der
// Schlaumeier (nur GET), bevor das Modell die Anweisungen bekommt.
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "cJSON.h"

#define DATA_URL_MAX    300
#define DATA_FIELDS_MAX 160
#define DATA_TEXT_MAX   6000        // so viel bekommt das Modell hoechstens je Adresse

// Platzhalter fuellen: {datum}, {datum+7}, {jahr}, {monat}, {tag}, {wert} (auch {date}, {year}, {month},
// {day}, {value}). value: was der Nutzer genannt hat. false = unbrauchbar oder zu lang
bool data_url(const char *tpl, const char *value, time_t now, char *out, size_t cap);
bool data_needs_value(const char *tpl);
// Nur die genannten Felder (mit Komma getrennt) behalten, der Aufbau drumherum bleibt. Leer = alles
void data_pick(cJSON *j, const char *fields);
// Laden und kuerzen. Haengt "daten" oder "fehler" an o an
void data_fetch(const char *url, const char *fields, cJSON *o);
