#pragma once
// MP3s von der SD-Karte: Hoergeschichten und Musik. Beim Abspielen ruht das Mikrofon, dann
// gelten nur die Tasten. In der Pause hoert er wieder zu. Alles ausser mp3_tool* gehoert
// in die Hauptschleife.
#include <stdbool.h>
#include <time.h>
#include "cJSON.h"

void mp3_init(void);             // beim Start: nachsehen, was auf der Karte ist
bool mp3_active(void);           // spielt oder pausiert
bool mp3_playing(void);

// Werkzeug "abspielen"; NULL, wenn nichts auf der Karte ist
cJSON *mp3_tool(void);
char *mp3_tool_run(const cJSON *args, bool *end_session, bool *widget);

// Hat abspielen geklappt? Dann braucht es keine gesprochene Antwort mehr, das Gespraech endet
// sofort. Rueckgabe: was im Verlauf als Antwort steht, sonst NULL.
const char *mp3_wanted(void);

// Nach einem Gespraech: gewuenschte Wiedergabe starten oder stoppen.
// cancelled: per Taste abgebrochen, dann passiert nichts. true = der Bildschirm ist vergeben.
bool mp3_after_session(bool cancelled);

void mp3_pause(void);            // still und merken; zeichnet nichts
void mp3_toggle(void);           // Pause und weiter
void mp3_stop(void);             // Stelle merken und aufhoeren
void mp3_show(void);             // Bildschirm zeichnen
// Oft aufrufen. screen_free: niemand sonst braucht gerade das Display.
void mp3_tick(time_t now, bool screen_free);
