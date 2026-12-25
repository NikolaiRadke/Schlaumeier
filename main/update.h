#pragma once
// Neue Firmware ueber das WLAN. Der Schlaumeier schaut einmal am Tag in firmware/manifest.json
// im GitHub-Repo und installiert nur, wenn jemand zustimmt. Es gibt zwei Plaetze fuer die Firmware:
// die neue kommt in den freien, und startet sie nicht richtig, nimmt der Bootloader wieder die alte.
#include <stdbool.h>
#include <stddef.h>

// Aufteilung des Flash-Speichers (partitions.csv). Steht als "ota" im Manifest; passt sie nicht,
// geht das Update nur per USB. Bei jeder Aenderung an partitions.csv und den Sprachmodellen
// hier und in tools/release.sh hochzaehlen.
#define UPDATE_LAYOUT 1

void update_init(void);                         // beim Start, im Hauptprogramm
bool update_check(const volatile bool *abort);  // Manifest laden; false = nicht erreichbar
bool update_available(char *version, size_t len);   // gibt es eine neuere Version?
bool update_testing(void);                      // laeuft diese Firmware zum ersten Mal?
// Laden, pruefen und schreiben. Zeigt den Fortschritt an und startet neu.
// Kehrt nur bei einem Fehler zurueck, mit einem Text fuers Display.
const char *update_install(void);
bool update_tick(void);                         // jede Sekunde; true: die neue Version ist gerade bestaetigt
void update_keep(void);                         // neue Version behalten, z. B. vor dem Ausschalten
void update_back(void);                         // Start misslungen: zurueck zur alten Version (falls es eine gibt)
