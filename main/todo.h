#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Todo-Listen: eine gemeinsame und je eine pro Person (Einstellung PERSONEN, durch Komma getrennt).
// Alles steht in einer Datei. Aufgaben einer Person beginnen mit ihrem Namen: "Anna: Zimmer aufräumen"
#define PEOPLE_MAX 8
#define PERSON_LEN 24
typedef struct { int n; char name[PEOPLE_MAX][PERSON_LEN]; } people_t;

void people_get(people_t *p);
int people_find(const people_t *p, const char *name);   // Groß/klein egal, -1 = unbekannt

// Eintraege fuers Display, eine Zeile je Eintrag (Aufrufer gibt mit free() frei). NULL = kein Speicher.
#define TODO_GROUPED -1        // alles, mit Zwischenueberschriften (beginnen mit TODO_HEAD)
#define TODO_FLAT    -2        // alles, "Anna: Zimmer aufräumen"
#define TODO_HEAD    '\x01'
char *todo_lines(int who);     // oder die Nummer einer Person

// Werkzeug "liste" mit liste=todo. Gibt die Antwort ans Modell zurueck; *who: was zu zeigen ist.
char *todo_run(const char *action, const char *person, const char *entry, int *who);
// Ergaenzt das Werkzeug "liste" um die Personen, falls welche eingetragen sind
void todo_extend_tool(cJSON *tool);
