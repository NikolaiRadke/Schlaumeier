#pragma once
// Freiwillige SD-Karte, nur fuer MP3s: Ordner mp3, darin gern ein Unterordner je Hoerspiel.
// Alles andere (Einstellungen, Notizen ...) liegt im internen Flash, siehe storage.h.
// Die Karte ist nur eingehaengt, solange jemand sie braucht.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CARD_ROOT "/sdcard"
#define CARD_MP3  CARD_ROOT "/mp3"

typedef enum { CARD_OK, CARD_NONE, CARD_BAD } card_state_t;   // da, keine Karte, nicht lesbar (z. B. exFAT)

typedef struct {
    char *file;             // Dateiname
    uint32_t size;
} track_t;

typedef struct {
    char *dir;              // Ordner unter mp3/, "" bei einzelnen Dateien direkt in mp3/
    track_t *tracks;        // sortiert
    int n;
} album_t;

void card_init(void);
void card_quiet(void);               // Fehlermeldungen des Treibers abschalten (ohne Karte normal)
card_state_t card_open(void);        // einhaengen; jedes CARD_OK braucht ein card_close()
void card_close(void);
bool card_space(uint32_t *total_mb, uint32_t *free_mb);

// Inhalt der Karte (im PSRAM). Zwischen card_lock() und card_unlock() bleibt er unveraendert.
void card_scan(void);                // neu einlesen, haengt die Karte selbst ein
void card_lock(void);
void card_unlock(void);
int card_albums(const album_t **out);
int card_tracks(void);               // MP3s insgesamt

bool card_delete(const char *rel);   // Datei unter mp3/ loeschen, leere Ordner gleich mit

// Hochladen: erst in eine Hilfsdatei, am Ende umbenennen. Ein Abbruch hinterlaesst nichts Halbes.
const char *card_put_begin(const char *rel, uint32_t len);   // NULL = ok, sonst der Grund
bool card_put_write(const uint8_t *data, size_t len);
bool card_put_end(bool keep);        // false: verwerfen
