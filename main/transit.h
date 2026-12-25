#pragma once
#include <stdbool.h>
#include <time.h>
#include "cJSON.h"
#include "ui.h"

// Abfahrten an einer Haltestelle in ganz Deutschland, ueber Transitous
// (freier Fahrplandienst, alle Verbuende, Echtzeit wo vorhanden).
// stop: Haltestellenname, wie man ihn sagt; nearest: unter den Treffern den
// naechstgelegenen zum eingestellten Ort nehmen (fuer die Heimat-Haltestellen).
// line: nur diese Linie (leer = alle). err: kurze Meldung fuer das Sprachmodell.
bool transit_departures(const char *stop, bool nearest, const char *line, int rows,
                        dep_board_t *b, char *err, int err_len);

// Verbindung von Tuer zu Tuer, zu Fuss und mit Bus und Bahn. from/to: Haltestelle, Adresse oder
// Ort; leer oder "zuhause" = Heimatadresse (oder ersatzweise die erste Heimat-Haltestelle).
// when: Abfahrt, bei arrive Ankunft; 0 = jetzt.
bool transit_route(const char *from, const char *to, time_t when, bool arrive, route_t *r, char *err, int err_len);
bool transit_has_home(void);
// Adresse suchen; found: so, wie der Fahrplandienst sie schreibt
bool transit_geocode(const char *address, float *lat, float *lon, char *found, int cap);
void transit_describe_route(const route_t *r, char *out, int cap);
bool transit_parse_plan(const char *json, route_t *r);

// Textfassung einer Tafel fuer das Sprachmodell (eine Zeile je Abfahrt)
void transit_describe(const dep_board_t *b, int rows, char *out, int cap);

// Grosse JSON-Antworten: die vielen kleinen Knoten kommen ins PSRAM
cJSON *json_parse_psram(const char *s);

// Fuer Tests: wertet die Antwort von /stoptimes aus
bool transit_parse_stoptimes(const char *json, const char *line, int rows, time_t now, dep_board_t *b);
