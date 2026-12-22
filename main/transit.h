#pragma once
#include <stdbool.h>
#include <time.h>
#include "ui.h"

// Abfahrten an einer Haltestelle in ganz Deutschland, ueber Transitous
// (freier Fahrplandienst, alle Verbuende, Echtzeit wo vorhanden).
// stop: Haltestellenname, wie man ihn sagt; nearest: unter den Treffern den
// naechstgelegenen zum eingestellten Ort nehmen (fuer die Heimat-Haltestellen).
// line: nur diese Linie (leer = alle). err: kurze Meldung fuer das Sprachmodell.
bool transit_departures(const char *stop, bool nearest, const char *line, int rows,
                        dep_board_t *b, char *err, int err_len);

// Textfassung einer Tafel fuer das Sprachmodell (eine Zeile je Abfahrt)
void transit_describe(const dep_board_t *b, int rows, char *out, int cap);

// Fuer Tests: wertet die Antwort von /stoptimes aus
bool transit_parse_stoptimes(const char *json, const char *line, int rows, time_t now, dep_board_t *b);
