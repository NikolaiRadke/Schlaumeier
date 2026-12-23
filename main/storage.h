#pragma once
#include <stdbool.h>
#include <stddef.h>

// Alle Dateien liegen im internen Flash (LittleFS, Partition "daten").
#define DATA_ROOT "/daten"

bool storage_init(void);           // Flash-Speicher einhaengen
bool storage_ok(void);
void storage_unmount(void);
void storage_erase(void);          // Werksreset: ganze Partition loeschen; danach neu starten        // vor dem Ausschalten: Schreiben abschliessen, aushaengen
int storage_free_kb(void);         // freier Platz, -1 = kein Speicher
bool storage_rename(const char *from, const char *to);
// Ganze Datei lesen (mit 0 abgeschlossen, Aufrufer gibt mit free() frei). NULL, wenn nicht da.
char *storage_read(const char *name, size_t *len);
// Ein Stueck lesen, ab Byte off. Gibt die gelesene Laenge zurueck, -1 = nicht da.
int storage_read_at(const char *name, size_t off, void *buf, size_t len);
bool storage_write(const char *name, const char *text);
bool storage_write_safe(const char *name, const char *text);   // ueber Hilfsdatei, fuer wichtige Dateien
bool storage_write_bin(const char *name, const void *data, size_t len);   // legt fehlenden Ordner an
bool storage_append_line(const char *name, const char *line);
// Zeilen entfernen, die 'needle' enthalten (Gross/Klein egal). Gibt die Anzahl zurueck.
int storage_remove_lines(const char *name, const char *needle);
int storage_list(const char *dir, char names[][40], int max);   // Dateien in einem Unterordner
bool storage_exists(const char *name);   // Datei oder Ordner vorhanden?
bool storage_remove(const char *name);
