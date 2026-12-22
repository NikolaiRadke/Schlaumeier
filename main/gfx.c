#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "gfx.h"

static uint8_t *s_buf;

uint8_t *gfx_buffer(void)
{
    if (!s_buf) {
        s_buf = heap_caps_malloc(GFX_W * GFX_H / 8, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        memset(s_buf, 0xFF, GFX_W * GFX_H / 8);
    }
    return s_buf;
}

void gfx_clear(void) { memset(gfx_buffer(), 0xFF, GFX_W * GFX_H / 8); }

void gfx_pixel(int x, int y, int c)
{
    if (x < 0 || y < 0 || x >= GFX_W || y >= GFX_H) return;
    uint8_t *b = &s_buf[y * (GFX_W / 8) + (x >> 3)];
    uint8_t m = 0x80 >> (x & 7);
    if (c == WHITE) *b |= m; else *b &= ~m;
}

void gfx_hline(int x, int y, int w, int c) { for (int i = 0; i < w; i++) gfx_pixel(x + i, y, c); }
void gfx_vline(int x, int y, int h, int c) { for (int i = 0; i < h; i++) gfx_pixel(x, y + i, c); }

void gfx_line(int x0, int y0, int x1, int y1, int c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_thick_line(int x0, int y0, int x1, int y1, int t, int c)
{
    for (int i = -(t / 2); i <= t / 2; i++)
        for (int j = -(t / 2); j <= t / 2; j++)
            gfx_line(x0 + i, y0 + j, x1 + i, y1 + j, c);
}

void gfx_rect(int x, int y, int w, int h, int c)
{
    gfx_hline(x, y, w, c); gfx_hline(x, y + h - 1, w, c);
    gfx_vline(x, y, h, c); gfx_vline(x + w - 1, y, h, c);
}

void gfx_fill_rect(int x, int y, int w, int h, int c)
{
    for (int j = 0; j < h; j++) gfx_hline(x, y + j, w, c);
}

void gfx_round_rect(int x, int y, int w, int h, int r, int c)
{
    gfx_hline(x + r, y, w - 2 * r, c); gfx_hline(x + r, y + h - 1, w - 2 * r, c);
    gfx_vline(x, y + r, h - 2 * r, c); gfx_vline(x + w - 1, y + r, h - 2 * r, c);
    gfx_arc(x + r, y + r, r, 180, 270, 1, c);
    gfx_arc(x + w - 1 - r, y + r, r, 270, 360, 1, c);
    gfx_arc(x + r, y + h - 1 - r, r, 90, 180, 1, c);
    gfx_arc(x + w - 1 - r, y + h - 1 - r, r, 0, 90, 1, c);
}

void gfx_bitmap(int x, int y, int w, int h, const uint8_t *bits, int c)
{
    int row = (w + 7) / 8;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (bits[j * row + i / 8] & (0x80 >> (i % 8))) gfx_pixel(x + i, y + j, c);
}

void gfx_circle(int cx, int cy, int r, int c) { gfx_arc(cx, cy, r, 0, 360, 1, c); }

void gfx_fill_circle(int cx, int cy, int r, int c)
{
    for (int y = -r; y <= r; y++) {
        int w = (int)sqrtf((float)(r * r - y * y));
        gfx_hline(cx - w, cy + y, 2 * w + 1, c);
    }
}

void gfx_arc(int cx, int cy, int r, int a0, int a1, int t, int c)
{
    int steps = (int)(r * 6.3f * (a1 - a0) / 360.0f) + 8;
    for (int k = 0; k < t; k++) {
        float rr = r - k;
        for (int i = 0; i <= steps; i++) {
            float a = (a0 + (a1 - a0) * (float)i / steps) * (float)M_PI / 180.0f;
            gfx_pixel(cx + (int)lroundf(rr * cosf(a)), cy + (int)lroundf(rr * sinf(a)), c);
        }
    }
}

void utf8_to_latin1(const char *in, char *out, int out_size)
{
    int o = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p && o < out_size - 1) {
        uint32_t cp;
        if (*p < 0x80) { cp = *p++; }
        else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
        else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
        else if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = 0x1F600; p += 4; }
        else { cp = '?'; p++; }
        const char *rep = NULL;
        switch (cp) {
            case 0x2018: case 0x2019: case 0x201A: rep = "'"; break;
            case 0x201C: case 0x201D: case 0x201E: rep = "\""; break;
            case 0x2013: case 0x2014: rep = "-"; break;
            case 0x2026: rep = "..."; break;
            case 0x20AC: rep = "EUR"; break;
            case 0x2022: rep = "\xB7"; break;
            case 0x0153: rep = "oe"; break;   // franzoesisch: coeur
            case 0x0152: rep = "OE"; break;
            case 0x202F: rep = " "; break;    // schmales Leerzeichen (vor ! ? : im Franzoesischen)
            case '\n': case '\r': case '\t': rep = " "; break;
            default: break;
        }
        if (rep) {
            while (*rep && o < out_size - 1) out[o++] = *rep++;
        } else if (cp >= 0x1F000) {
            // Emoji weglassen
        } else if (cp < 256) {
            out[o++] = (char)cp;
        } else {
            out[o++] = '?';
        }
    }
    out[o] = 0;
}

static int glyph_w(const font_t *f, uint8_t ch)
{
    if (ch < f->first || ch > f->last) ch = '?';
    return f->glyphs[ch - f->first].width;
}

static int draw_glyph(const font_t *f, int x, int y, uint8_t ch, int c)
{
    if (ch < f->first || ch > f->last) ch = '?';
    const font_glyph_t *g = &f->glyphs[ch - f->first];
    const uint8_t *bm = f->bitmap + g->offset;
    int rb = (g->width + 7) / 8;
    for (int yy = 0; yy < f->height; yy++)
        for (int xx = 0; xx < g->width; xx++)
            if (bm[yy * rb + (xx >> 3)] & (0x80 >> (xx & 7))) gfx_pixel(x + xx, y + yy, c);
    return g->width;
}

static int latin_width(const font_t *f, const char *s, int n)
{
    int w = 0;
    for (int i = 0; i < n && s[i]; i++) w += glyph_w(f, (uint8_t)s[i]);
    return w;
}

int gfx_text_width(const font_t *f, const char *utf8)
{
    char tmp[256];
    utf8_to_latin1(utf8, tmp, sizeof(tmp));
    return latin_width(f, tmp, strlen(tmp));
}

static int latin_text(const font_t *f, int x, int y, const char *s, int n, int c)
{
    int x0 = x;
    for (int i = 0; i < n && s[i]; i++) x += draw_glyph(f, x, y, (uint8_t)s[i], c);
    return x - x0;
}

int gfx_text(const font_t *f, int x, int y, const char *utf8, int c)
{
    char tmp[256];
    utf8_to_latin1(utf8, tmp, sizeof(tmp));
    return latin_text(f, x, y, tmp, strlen(tmp), c);
}

void gfx_text_aligned(const font_t *f, int y, const char *utf8, gfx_align_t a, int c)
{
    int w = gfx_text_width(f, utf8);
    int x = a == ALIGN_LEFT ? 2 : a == ALIGN_CENTER ? (GFX_W - w) / 2 : GFX_W - w - 2;
    gfx_text(f, x, y, utf8, c);
}

// Bricht Latin-1-Text ab Position start in ein Rechteck um. ellipsis: letzte
// Zeile mit "..." kuerzen, wenn nicht alles passt. *end_pos: erste nicht
// gezeigte Position. Rueckgabe: Zahl der Zeilen.
static int wrap_box(const font_t *f, int x, int y, int w, int h, const char *s, int n, int start,
                    gfx_align_t a, bool draw, int c, bool ellipsis, int *end_pos)
{
    int max_lines = h / f->height;
    int line = 0, pos = start;
    while (pos < n && s[pos] == ' ') pos++;
    while (pos < n && line < max_lines) {
        while (s[pos] == ' ') pos++;
        // so viele Woerter wie passen
        int end = pos, last_break = -1;
        while (end < n && latin_width(f, s + pos, end - pos + 1) <= w) {
            if (s[end] == ' ') last_break = end;
            end++;
        }
        if (end == pos) end = pos + 1;  // ueberlanges Wort hart umbrechen
        int cut = end;
        if (end < n && last_break > pos) cut = last_break;
        bool last_line = ellipsis && (line == max_lines - 1) && cut < n;
        if (draw) {
            int lw = latin_width(f, s + pos, cut - pos);
            if (last_line) {
                // letzte Zeile kuerzen und "..." anhaengen
                int dots = latin_width(f, "...", 3);
                while (cut > pos && latin_width(f, s + pos, cut - pos) + dots > w) cut--;
                lw = latin_width(f, s + pos, cut - pos) + dots;
            }
            int xx = a == ALIGN_LEFT ? x : a == ALIGN_CENTER ? x + (w - lw) / 2 : x + w - lw;
            int adv = latin_text(f, xx, y + line * f->height, s + pos, cut - pos, c);
            if (last_line) latin_text(f, xx + adv, y + line * f->height, "...", 3, c);
        }
        pos = cut;
        line++;
        while (pos < n && s[pos] == ' ') pos++;
    }
    if (end_pos) *end_pos = pos;
    return line;
}

int gfx_text_box(const font_t *f, int x, int y, int w, int h, const char *utf8, gfx_align_t a, bool draw, int c)
{
    int len = strlen(utf8) + 8;
    char *s = malloc(len);
    if (!s) return 0;
    utf8_to_latin1(utf8, s, len);
    int lines = wrap_box(f, x, y, w, h, s, strlen(s), 0, a, draw, c, true, NULL);
    free(s);
    return lines * f->height;
}

int gfx_text_page(const font_t *f, int x, int y, int w, int h, const char *utf8, int start, gfx_align_t a, bool draw, int c)
{
    int len = strlen(utf8) + 8;
    char *s = malloc(len);
    if (!s) return -1;
    utf8_to_latin1(utf8, s, len);
    int n = strlen(s), end = n;
    if (start < n) wrap_box(f, x, y, w, h, s, n, start, a, draw, c, false, &end);
    free(s);
    return end >= n ? -1 : end;
}
