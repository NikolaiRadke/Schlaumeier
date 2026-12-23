#pragma once
// Empfang grosser Dateien ueber USB: Bloecke mit Kopf (Laenge und CRC32, je 4 Byte, Little
// Endian), dann die Daten. Jeder Block wird geschrieben und quittiert. Laenge UP_ABORT bricht ab.
// Ohne ESP-Aufrufe, damit es sich am Rechner pruefen laesst (doku/quelle/uploadtest.c).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UP_BLOCK  16384
#define UP_WINDOW 3                    // so viele Bloecke darf der Rechner vorausschicken
#define UP_ABORT  0xFFFFFFFFu

typedef enum { UP_MORE, UP_ACK, UP_DONE, UP_CANCEL, UP_CORRUPT, UP_WRITE } up_result_t;

typedef struct {
    uint8_t head[8];
    int head_n;
    uint32_t block_len, block_got;
    uint32_t total, got;               // Datei: erwartet, geschrieben
    uint8_t *block;                    // UP_BLOCK Bytes
    uint32_t (*crc)(const uint8_t *d, size_t n);
    bool (*write)(const uint8_t *d, size_t n);
} upload_t;

void upload_begin(upload_t *u, uint32_t total);
// Nimmt hoechstens bis zum Ende eines Blocks; *used = verbrauchte Bytes. Bei UP_MORE und UP_ACK weiter.
up_result_t upload_feed(upload_t *u, const uint8_t *d, size_t n, size_t *used);
