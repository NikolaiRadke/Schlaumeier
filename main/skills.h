#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Skills: Textdateien skills/<id>.txt im Flash-Speicher, bearbeitet auf der Konfigseite.
//   Name: Einmaleins-Quiz
//   Wann: Wenn jemand das Einmaleins ueben will.
//   ---
//   Anweisungen ...
// Das Modell sieht nur Name und "Wann" und laedt die Anweisungen mit dem Werkzeug "skill".

#define SKILL_DIR     "skills"
#define SKILL_ID_MAX  24
#define SKILL_MAX     20
#define SKILL_FILE_MAX (8 * 1024)

void skills_init(void);                    // legt beim ersten Start einen Beispielskill an
bool skills_valid_id(const char *id);      // a-z, 0-9, _ und -, hoechstens SKILL_ID_MAX Zeichen
bool skills_valid_path(const char *path);  // "skills/<id>.txt"
int skills_names(char names[][64], int max);   // Namen zum Anzeigen; gibt zurueck, wie viele es insgesamt sind
char *skills_summary(void);                // Liste fuer die Anweisungen ans Modell (NULL, wenn keine)
bool skills_called(const char *transcript, char id[SKILL_ID_MAX + 1]);   // "Skill Fußball": welcher ist gemeint?
cJSON *skills_tool(void);                  // Werkzeug "skill" (NULL, wenn keine Skills da sind)
// Steht am Anfang der Anweisungen "#websuche", sind sie ein Suchauftrag, den die Firmware selbst
// ausfuehrt: Sie zeigt das Ergebnis als Tabelle. Gibt den Auftrag zurueck (free), sonst NULL.
#define SKILL_SEARCH_MARK "#websuche"
char *skills_search_order(const char *id);
char *skills_load(const char *id);         // Ergebnis des Werkzeugs als JSON-Text
