#pragma once
#include <stdbool.h>
#include <time.h>
#include "cJSON.h"
#include "table.h"

// Skills: Textdateien skills/<id>.txt im Flash-Speicher, bearbeitet auf der Konfigseite.
//   Name: Einmaleins-Quiz
//   Wann: Wenn jemand das Einmaleins ueben will.
//   Zeit: Mo-Fr 07:00                       (kann fehlen: startet dann von selbst, siehe plan.h)
//   Daten: https://example.org/{datum}.json (kann fehlen, bis zu 3 Zeilen, siehe data.h)
//   Felder: name, punkte                    (kann fehlen: nur diese Felder der Daten)
//   ---
//   Anweisungen ...
// Beginnen sie mit "#websuche" oder "#stundenplan", arbeitet die Firmware sie selbst ab (siehe unten).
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
// Steht dort "#stundenplan" (oder "#timetable"), vergleicht die Firmware die normale Woche mit den
// Kalendern unter "Daten:" (siehe timetable.h). day: der gefragte Tag. false = kein solcher Skill (mit t = NULL nur das pruefen)
bool skills_timetable(const char *id, const char *day, table_t *t);
bool skills_live(const char *id);          // holt der Skill Daten aus dem Internet?
char *skills_load(const char *id, const char *value);   // Ergebnis des Werkzeugs als JSON-Text; laedt auch die Daten

// Skills mit "Zeit:". Nur aus dem Haupt-Task aufrufen
void skills_plan_reload(void);             // nach dem Start und wenn sich ein Skill geaendert hat
// Ist ein Skill dran? Er bleibt es bis zu 10 Minuten lang, falls gerade etwas anderes laeuft
bool skills_due(time_t now, char id[SKILL_ID_MAX + 1], char name[64]);
void skills_due_done(const char *id);
