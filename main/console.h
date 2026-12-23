#pragma once
#include <stdbool.h>
// Befehle ueber USB fuer die Konfigurationsseite (siehe console.c)
void console_start(void);   // Lese-Task starten
void console_poll(void);    // oft aufrufen (Hauptprogramm): Befehle ausfuehren
bool console_uploading(void);       // die Seite schickt gerade MP3s auf die SD-Karte
void console_upload_abort(void);    // abbrechen, z. B. vor dem Ausschalten; wartet, bis die Karte frei ist
