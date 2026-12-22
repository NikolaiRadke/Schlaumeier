#pragma once
// Befehle ueber USB fuer die Konfigurationsseite (siehe console.c)
void console_start(void);   // Lese-Task starten
void console_poll(void);    // oft aufrufen (Hauptprogramm): Befehle ausfuehren
