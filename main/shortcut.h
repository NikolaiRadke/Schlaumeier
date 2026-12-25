#pragma once
#include <stdbool.h>
// Kurzbefehle: Sagt jemand nach dem Wake Word nur "Einkaufsliste" oder "Status", zeigt der
// Schlaumeier das gleich an, ohne das Sprachmodell zu fragen und ohne etwas zu sagen.
typedef enum { SC_NONE, SC_GALLERY, SC_DEPARTURES, SC_SHOPPING, SC_TODO, SC_EVENTS, SC_WEATHER, SC_SKILLS, SC_STATUS, SC_UPDATE } shortcut_t;

// Kleinschreiben (ASCII und Umlaute in UTF-8), Satzzeichen zu Leerzeichen
void text_normalize(const char *in, char *out, int cap);
// Ist die Abschrift nichts als ein Kurzbefehl (in der eingestellten Sprache)?
shortcut_t shortcut_match(const char *transcript);
// Verlangt die Abschrift diesen Skill beim Namen ("Skill Fußball")?
bool shortcut_skill(const char *transcript, const char *name);
// Wortliste fuer die Abschrift: Kurzbefehle und Namen der Skills, damit kurze Woerter nicht
// verhoert werden ("Skills" kam als "Hilf" an). Rueckgabe: Anzahl.
#define SHORTCUT_HINTS 20
int shortcut_hints(char out[][64], int max);

// Aus dem Gespraech: Kurzbefehl vormerken. Er laeuft, wenn das Gespraech zu ist (Hauptprogramm).
void shortcut_set(shortcut_t s);
bool shortcut_pending(void);
shortcut_t shortcut_take(void);
// Fuehrt ihn aus. Rueckgabe: so viele Sekunden soll die Anzeige stehen bleiben.
int shortcut_run(shortcut_t s);
