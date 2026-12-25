#pragma once
#include <stdbool.h>
#include "ui.h"

// Tabelle aus der Antwort eines Sprachmodells lesen: Zeilen mit Spalten, durch | getrennt,
// davor "Titel: ...". Quellen, Markdown und Kommentare fallen weg.
typedef struct {
    char title[48];
    char head[160];
    char row[TABLE_ROWS][160];
    int n;
    char say[400];             // "Sagen: ...": fertige Saetze zum Vorlesen, leer wenn sie fehlen
} table_t;

// hint: Text, in dem der gesuchte Eintrag vorkommt (z. B. der Verein). Hat das Modell keine
// Zeile mit ">" hervorgehoben, wird die eine Zeile markiert, die ein Wort daraus enthaelt.
bool table_parse(const char *txt, const char *hint, table_t *t);
