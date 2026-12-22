#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "fonts.h"

#define GFX_W 200
#define GFX_H 200
#define BLACK 0
#define WHITE 1

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } gfx_align_t;

uint8_t *gfx_buffer(void);
void gfx_clear(void);
void gfx_pixel(int x, int y, int c);
void gfx_hline(int x, int y, int w, int c);
void gfx_vline(int x, int y, int h, int c);
void gfx_line(int x0, int y0, int x1, int y1, int c);
void gfx_thick_line(int x0, int y0, int x1, int y1, int t, int c);
void gfx_rect(int x, int y, int w, int h, int c);
void gfx_fill_rect(int x, int y, int w, int h, int c);
void gfx_round_rect(int x, int y, int w, int h, int r, int c);
void gfx_circle(int cx, int cy, int r, int c);
void gfx_fill_circle(int cx, int cy, int r, int c);
// Bogen in Grad (0 = rechts, 90 = unten), Dicke t
void gfx_arc(int cx, int cy, int r, int a0, int a1, int t, int c);
// 1-Bit-Bild (Zeilen MSB zuerst, gesetztes Bit = Farbe c)
void gfx_bitmap(int x, int y, int w, int h, const uint8_t *bits, int c);

// Text: UTF-8 rein, intern Latin-1. Rueckgabe: Breite in Pixeln.
int gfx_text_width(const font_t *f, const char *utf8);
int gfx_text(const font_t *f, int x, int y, const char *utf8, int c);
void gfx_text_aligned(const font_t *f, int y, const char *utf8, gfx_align_t a, int c);
// Umbruch in ein Rechteck. Gibt die Hoehe zurueck; zeichnet nichts, wenn draw=false.
// Text, der nicht passt, endet mit "...".
int gfx_text_box(const font_t *f, int x, int y, int w, int h, const char *utf8, gfx_align_t a, bool draw, int c);
// Eine Seite eines langen Textes, ab Zeichen start (Latin-1-Position, 0 = Anfang).
// Gibt den Anfang der naechsten Seite zurueck, oder -1, wenn der Rest passt.
int gfx_text_page(const font_t *f, int x, int y, int w, int h, const char *utf8, int start, gfx_align_t a, bool draw, int c);

// UTF-8 nach Latin-1 (unbekannte Zeichen werden zu '?', Sonderfaelle wie
// typografische Anfuehrungszeichen werden ersetzt).
void utf8_to_latin1(const char *in, char *out, int out_size);
