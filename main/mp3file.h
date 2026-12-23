#pragma once
// Eine MP3-Datei Stueck fuer Stueck dekodieren (minimp3) und Namen von
// Geschichten vergleichen. Ohne ESP-Aufrufe, laeuft auch am Rechner
// (doku/quelle/mp3test.c).
#include <stdbool.h>
#include <stdint.h>
#include "minimp3.h"

#define MP3_BUF 16384          // Lesepuffer; minimp3 will mehrere Frames auf einmal sehen
#define MP3_PCM MINIMP3_MAX_SAMPLES_PER_FRAME

typedef struct {
    int fd;
    uint32_t size;             // Dateigroesse
    uint32_t start;            // hinter dem ID3-Kopf (Titelbild usw.)
    uint32_t off;              // Dateiposition von buf[0]
    int len, pos;              // gueltige und verbrauchte Bytes in buf
    bool eof, fail;            // Ende erreicht, Lesefehler (Karte gezogen)
    uint8_t *io;               // DMA-faehiger Puffer zum Lesen
    int io_size;
    uint32_t frame_off;        // Anfang des zuletzt dekodierten Frames
    int hz, channels, kbps;
    mp3dec_t dec;
    uint8_t buf[MP3_BUF];
} mp3file_t;

// io: Puffer, ueber den gelesen wird (im internen RAM geht es mehrfach schneller)
bool mp3file_open(mp3file_t *f, const char *path, uint8_t *io, int io_size);
void mp3file_seek(mp3file_t *f, uint32_t off);
// Naechster Frame nach pcm (MP3_PCM Werte Platz). Gibt die Samples je Kanal zurueck, 0 = Ende oder Fehler (f->fail).
int mp3file_next(mp3file_t *f, int16_t *pcm);
void mp3file_close(mp3file_t *f);

// ---- Namen --------------------------------------------------------------------------
int name_cmp(const char *a, const char *b);        // natuerlich sortieren: "Folge 2" vor "Folge 10"
bool name_is_mp3(const char *name);                // endet auf .mp3, keine versteckte Datei
// Wie gut passt die Bitte zum Namen? 0..100; *exact, wenn im Namen kein Wort uebrig bleibt
int name_match(const char *query, const char *name, bool *exact);
// Pfad unter mp3/, den die Einrichtungsseite anlegen oder loeschen darf
bool name_valid_path(const char *path);
