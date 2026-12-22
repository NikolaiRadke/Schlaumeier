#pragma once
#include "cJSON.h"

// Gespraechsverlauf: die letzten Wortwechsel als Text (verlauf.txt)
void memory_init(void);
void memory_add(char role, const char *text);   // role: 'U' (du) oder 'A' (Schlaumeier)
// Haengt die gespeicherten Wortwechsel als conversation.item.create-Ereignisse an 'events' an
void memory_history_events(cJSON *events);
// Instruktionen fuer die Sitzung (Persoenlichkeit, Datum, Notizen, Limit)
char *memory_build_instructions(void);
// Fuer Chat-Schnittstellen: {"role","content"}-Nachrichten anhaengen
void memory_history_messages(cJSON *msgs);
// Verlauf als Text (fuer Anweisungen), NULL wenn leer; free() durch Aufrufer
char *memory_history_text(void);
