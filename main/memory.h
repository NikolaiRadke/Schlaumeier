#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Gespraechsverlauf: die letzten Wortwechsel als Text (verlauf.txt)
void memory_init(void);
void memory_add(char role, const char *text);   // role: 'U' (du) oder 'A' (Schlaumeier)
// Haengt die gespeicherten Wortwechsel als conversation.item.create-Ereignisse an 'events' an
void memory_history_events(cJSON *events);
// Instruktionen fuer die Sitzung (Persoenlichkeit, Notizen, mit 'with_now' auch Datum und Limit)
char *memory_build_instructions(bool with_now);
char *memory_now(void);     // nur Datum, Uhrzeit und Limit; free() durch Aufrufer
// Fuer Chat-Schnittstellen: {"role","content"}-Nachrichten anhaengen
void memory_history_messages(cJSON *msgs);
// Verlauf als Text (fuer Anweisungen), NULL wenn leer; free() durch Aufrufer
char *memory_history_text(void);
