#pragma once
#include <stdint.h>

typedef struct {
    uint32_t offset;   // Start im Bitmap-Array
    uint8_t width;     // Breite in Pixeln (= Vorschub)
} font_glyph_t;

typedef struct {
    uint8_t height;    // Zeilenhoehe in Pixeln
    uint8_t ascent;    // Abstand Oberkante bis Grundlinie
    uint8_t first;     // erstes Zeichen (Latin-1)
    uint8_t last;      // letztes Zeichen (Latin-1)
    const font_glyph_t *glyphs;
    const uint8_t *bitmap;  // zeilenweise, 1 Bit pro Pixel, MSB links
} font_t;

extern const font_t font_text;   // 15 px, Fliesstext
extern const font_t font_small;  // 12 px, wenn eine Antwort sonst nicht passt
extern const font_t font_title;  // 20 px fett, Ueberschriften
extern const font_t font_big;    // 44 px fett, grosse Zahlen
