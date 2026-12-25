// Bildschirme des Schlaumeiers. Alles wird in einen 1-Bit-Puffer gezeichnet
// und per Partial Refresh ausgegeben.
#include "esp_attr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "qrcode.h"
#include "epd.h"
#include "gfx.h"
#include "config.h"
#include "usage.h"
#include "storage.h"
#include "ui.h"
#include "todo.h"
#include "update.h"
#include "cal.h"
#include "lang.h"
#include "logo.h"

#define FOLLOW_TXT T("Rückfrage möglich", "Ask a follow-up", "Puedes seguir", "Tu peux continuer", "Puoi continuare")
#include "tools.h"
#include "battery.h"
#include "wake.h"

static SemaphoreHandle_t s_lock;      // schuetzt den Zeichenpuffer
static SemaphoreHandle_t s_kick;      // neues Bild liegt bereit
static uint8_t *s_pending;            // fertiges Bild fuer die Display-Task
static bool s_pending_full = true;    // erstes Bild mit vollem Refresh
static bool s_widget = false;
static bool s_screen_idle = false;    // zuletzt gezeichnet: Ruhebildschirm
static bool s_frame_on = false;       // Ruhebildschirm zeigt gerade ein Bild (Bilderrahmen)
static int s_who = -1, s_who_page;    // gezeigte Todo-Liste einer Person und deren Seite, -1 = keine
static int s_home_idx = -1;           // gezeigte Seite hinter dem Startbildschirm, -1 = keine
static bool s_player_on = false;      // MP3-Spieler ist gerade zu sehen
static bool s_dep_on = false;         // Abfahrtstafel ist gerade zu sehen
static volatile uint32_t s_req_seq = 0, s_done_seq = 0;   // fuer ui_wait_shown()


// Das E-Paper braucht pro Refresh eine halbe bis zwei Sekunden. Damit niemand
// darauf wartet, zeichnen alle in den Puffer und eine eigene Task schickt das
// jeweils neueste Bild ans Display. Zwischenstaende werden uebersprungen.
static void display_task(void *arg)
{
    uint8_t *frame = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    for (;;) {
        xSemaphoreTake(s_kick, portMAX_DELAY);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        memcpy(frame, s_pending, EPD_BUF_SIZE);
        bool full = s_pending_full;
        s_pending_full = false;
        uint32_t seq = s_req_seq;
        xSemaphoreGive(s_lock);
        epd_show(frame, full);
        s_done_seq = seq;
    }
}

void ui_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_kick = xSemaphoreCreateBinary();
    s_pending = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_INTERNAL);
    gfx_buffer();
    xTaskCreatePinnedToCore(display_task, "display", 4096, NULL, 3, NULL, 0);
}

// Lange Antworten: Seiten, die von selbst weiterblaettern
#define PAGE_MAX 12
#define ANS_X 6
#define ANS_Y 32
#define ANS_W 188
#define ANS_H 148
static char *s_ans;                       // Kopie der gezeigten Antwort
static const font_t *s_ans_font = &font_text;
static int s_ans_start[PAGE_MAX + 1];     // Anfang jeder Seite (Latin-1-Position)
static bool s_offer_on;                   // Frage nach dem Firmware-Update ist zu sehen
static int s_ans_pages, s_ans_page, s_ans_round;
static bool s_ans_follow;
static volatile bool s_ans_on;            // Antwortseiten sind gerade zu sehen
static volatile int64_t s_ans_next_us;    // naechstes Umblaettern

static void begin(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    gfx_clear();
    s_screen_idle = false;
    s_frame_on = false;
    s_home_idx = -1;
    s_who = -1;
    s_ans_on = false;
    s_dep_on = false;
    s_player_on = false;
    s_offer_on = false;
}

// ---- Verlauf der letzten Anzeigen -------------------------------------------------
// Innerhalb von begin()/end() aufrufen, nachdem fertig gezeichnet ist. Alles im
// PSRAM; der interne RAM ist wegen der Spracherkennung knapp.
#define HIST_N 10
typedef struct {
    ui_replay_t kind;
    uint32_t seq;               // fortlaufende Nummer, bestimmt die Datei im Speicher
    bool dirty;                 // muss noch gespeichert werden
    bool full;                  // mit vollem Refresh zeigen (Fotos)
    uint8_t *frame;             // Kopie des Bildes
    char *text;                 // bei Antworten: der Text (fuer Seiten)
    char dep_stop[64], dep_line[16];   // bei Abfahrten: die Abfrage
} hist_entry_t;
static EXT_RAM_BSS_ATTR hist_entry_t s_hist[HIST_N];   // [0] = neueste
static int s_hist_n;
static bool s_hist_frozen;      // beim Zurueckblaettern nichts Neues eintragen
static char s_dep_q_stop[64], s_dep_q_line[16];
static uint32_t s_hist_seq;     // zuletzt vergebene Nummer

static void remember(ui_replay_t kind, bool full)
{
    if (s_hist_frozen) return;
    hist_entry_t *top = s_hist_n ? &s_hist[0] : NULL;
    // Dieselbe Anzeige noch einmal (Antwort nach dem Rueckfragefenster, Minutentakt
    // der Abfahrtstafel): nur auffrischen, keinen neuen Eintrag
    bool same = top && top->kind == kind &&
        ((kind == REPLAY_ANSWER && top->text && s_ans && !strcmp(top->text, s_ans)) ||
         (kind == REPLAY_DEPARTURES && !strcmp(top->dep_stop, s_dep_q_stop) && !strcmp(top->dep_line, s_dep_q_line)));
    if (!same) {
        hist_entry_t old = s_hist[HIST_N - 1];
        if (s_hist_n == HIST_N) { free(old.text); old.text = NULL; }
        else old.frame = NULL;
        memmove(&s_hist[1], &s_hist[0], (HIST_N - 1) * sizeof(hist_entry_t));
        memset(&s_hist[0], 0, sizeof(hist_entry_t));
        s_hist[0].frame = old.frame;          // Bildspeicher wiederverwenden
        s_hist[0].seq = ++s_hist_seq;
        if (s_hist_n < HIST_N) s_hist_n++;
        top = &s_hist[0];
    }
    top->dirty = true;
    if (!top->frame) top->frame = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_SPIRAM);
    if (!top->frame) { top->kind = REPLAY_NONE; return; }
    memcpy(top->frame, gfx_buffer(), EPD_BUF_SIZE);
    top->kind = kind;
    top->full = full;
    if (kind == REPLAY_ANSWER && !same) {
        free(top->text);
        size_t n = strlen(s_ans ? s_ans : "") + 1;
        top->text = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
        if (top->text) memcpy(top->text, s_ans ? s_ans : "", n);
    }
    if (kind == REPLAY_DEPARTURES) {
        snprintf(top->dep_stop, sizeof(top->dep_stop), "%s", s_dep_q_stop);
        snprintf(top->dep_line, sizeof(top->dep_line), "%s", s_dep_q_line);
    }
}

static void end(void)
{
    s_req_seq++;
    memcpy(s_pending, gfx_buffer(), EPD_BUF_SIZE);
    xSemaphoreGive(s_lock);
    xSemaphoreGive(s_kick);
}

static void title_bar(const char *title)
{
    if (gfx_text_width(&font_title, title) <= 196) {
        gfx_text_aligned(&font_title, 2, title, ALIGN_CENTER, BLACK);
    } else {
        // zu lang (z. B. Artikelname): kleinere Schrift, notfalls gekuerzt
        char t[72];
        int len = strlen(title);
        if (len > 60) len = 60;
        for (;;) {
            while (len > 0 && ((unsigned char)title[len] & 0xC0) == 0x80) len--;   // UTF-8-Grenze
            snprintf(t, sizeof(t), "%.*s%s", len, title, len < (int)strlen(title) ? "..." : "");
            if (len <= 1 || gfx_text_width(&font_text, t) <= 196) break;
            len--;
        }
        gfx_text_aligned(&font_text, 6, t, ALIGN_CENTER, BLACK);
    }
    gfx_hline(6, 27, 188, BLACK);
}

static void fmt_dollar(char *out, size_t n, float v)
{
    // Komma statt Punkt, wie man es hier liest
    snprintf(out, n, v < 1.0f ? "%.3f $" : "%.2f $", v);
    for (char *p = out; *p; p++) if (*p == '.') *p = ',';
}

// ---- Gesicht ----------------------------------------------------------------
static void draw_face(face_t f, int cx, int cy, int s)
{
    // s = Skalierung in Prozent
#define S(v) ((v) * s / 100)
    int ex = S(32), ey = S(-14), er = S(11);
    gfx_round_rect(cx - S(70), cy - S(58), S(140), S(116), S(30), BLACK);
    gfx_round_rect(cx - S(69), cy - S(57), S(138), S(114), S(29), BLACK);
    switch (f) {
        case FACE_SLEEPING:
            gfx_arc(cx - ex, cy + ey, er, 20, 160, 3, BLACK);
            gfx_arc(cx + ex, cy + ey, er, 20, 160, 3, BLACK);
            gfx_hline(cx - S(12), cy + S(28), S(24), BLACK);
            // rechts neben dem Kopf, damit sie nicht auf der Umrandung liegen
            gfx_text(&font_title, cx + S(70) + 5, cy - S(38), "z", BLACK);
            gfx_text(&font_text, cx + S(70) + 18, cy - S(38) - 15, "z", BLACK);
            break;
        case FACE_THINKING:
            gfx_circle(cx - ex, cy + ey, er, BLACK);
            gfx_circle(cx + ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx - ex + S(5), cy + ey - S(5), S(5), BLACK);
            gfx_fill_circle(cx + ex + S(5), cy + ey - S(5), S(5), BLACK);
            gfx_thick_line(cx - S(14), cy + S(30), cx + S(14), cy + S(26), 3, BLACK);
            for (int i = 0; i < 3; i++) gfx_fill_circle(cx + S(30) + i * S(9), cy - S(36) - i * S(6), S(2) + i, BLACK);
            break;
        case FACE_SPEAKING:
            gfx_fill_circle(cx - ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx + ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx - ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_fill_circle(cx + ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_fill_circle(cx, cy + S(28), S(13), BLACK);
            gfx_fill_rect(cx - S(14), cy + S(14), S(28), S(9), WHITE);
            break;
        case FACE_LISTENING:
            gfx_fill_circle(cx - ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx + ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx - ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_fill_circle(cx + ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_circle(cx, cy + S(28), S(6), BLACK);
            // Schallwellen links und rechts
            for (int i = 0; i < 3; i++) {
                gfx_arc(cx - S(70), cy, S(10) + i * S(8), 135, 225, 2, BLACK);
                gfx_arc(cx + S(70), cy, S(10) + i * S(8), -45, 45, 2, BLACK);
            }
            break;
        case FACE_SAD:
            gfx_fill_circle(cx - ex, cy + ey, S(6), BLACK);
            gfx_fill_circle(cx + ex, cy + ey, S(6), BLACK);
            gfx_arc(cx, cy + S(44), S(18), 220, 320, 3, BLACK);
            break;
        case FACE_IDLE:
        default:
            gfx_fill_circle(cx - ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx + ex, cy + ey, er, BLACK);
            gfx_fill_circle(cx - ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_fill_circle(cx + ex + S(3), cy + ey - S(4), S(3), WHITE);
            gfx_arc(cx, cy + S(8), S(24), 30, 150, 3, BLACK);
            break;
    }
#undef S
}

void ui_boot(const char *msg)
{
    // Startbildschirm: Logo, Name, Statuszeile, Adresse
    begin();
    gfx_bitmap((GFX_W - LOGO_W) / 2, 4, LOGO_W, LOGO_H, logo_bits, BLACK);
    gfx_text_aligned(&font_title, 112, "Schlaumeier", ALIGN_CENTER, BLACK);
    gfx_text_box(&font_text, 4, 140, 192, 2 * font_text.height + 2, msg, ALIGN_CENTER, true, BLACK);
    gfx_text_aligned(&font_small, 184, "www.monstermaker.de", ALIGN_CENTER, BLACK);
    end();
}

void ui_face(face_t f, const char *status)
{
    s_widget = false;
    begin();
    title_bar("Schlaumeier");
    draw_face(f, 100, 98, 100);
    if (status) gfx_text_box(&font_text, 4, 164, 192, 36, status, ALIGN_CENTER, true, BLACK);
    end();
}

// Wie lange eine Seite stehen bleibt: in der ersten Runde ungefaehr im
// Sprechtempo (rund 14 Zeichen pro Sekunde), danach alle 10 Sekunden.
static int page_ms(int page)
{
    if (s_ans_round > 0) return 10000;
    int chars = s_ans_start[page + 1] - s_ans_start[page];
    int ms = chars * 1000 / 14;
    return ms < 5000 ? 5000 : ms > 15000 ? 15000 : ms;
}

// Zeichnet die aktuelle Seite. Aufruf mit gesperrtem Puffer (nach begin()).
static void draw_answer_page(void)
{
    title_bar("Schlaumeier");
    gfx_text_page(s_ans_font, ANS_X, ANS_Y, ANS_W, ANS_H, s_ans, s_ans_start[s_ans_page], ALIGN_LEFT, true, BLACK);
    if (s_ans_follow || s_ans_pages > 1) gfx_hline(6, 181, 188, BLACK);
    if (s_ans_follow) {
        // kleines Ohr: Rueckfrage moeglich
        if (s_ans_pages > 1) gfx_text(&font_text, 6, 183, FOLLOW_TXT, BLACK);
        else gfx_text_aligned(&font_text, 183, FOLLOW_TXT, ALIGN_CENTER, BLACK);
    }
    if (s_ans_pages > 1) {
        char pg[24];
        snprintf(pg, sizeof(pg), "%d/%d", s_ans_page + 1, s_ans_pages);
        int x = s_ans_follow ? 194 - gfx_text_width(&font_text, pg) : (GFX_W - gfx_text_width(&font_text, pg)) / 2;
        gfx_text(&font_text, x, 183, pg, BLACK);
    }
    s_ans_on = true;
}

static void layout_answer(const char *text)
{
    free(s_ans);
    s_ans = strdup(text);
    if (!s_ans) s_ans = strdup("");
    s_ans_page = 0;
    s_ans_round = 0;
    s_ans_start[0] = 0;
    // 1. passt in normaler Schrift  2. passt klein  3. Seiten in normaler Schrift
    if (gfx_text_page(&font_text, ANS_X, ANS_Y, ANS_W, ANS_H, s_ans, 0, ALIGN_LEFT, false, BLACK) < 0) {
        s_ans_font = &font_text;
        s_ans_pages = 1;
    } else if (gfx_text_page(&font_small, ANS_X, ANS_Y, ANS_W, ANS_H, s_ans, 0, ALIGN_LEFT, false, BLACK) < 0) {
        s_ans_font = &font_small;
        s_ans_pages = 1;
    } else {
        s_ans_font = &font_text;
        int n = 0, pos = 0;
        while (n < PAGE_MAX) {
            s_ans_start[n++] = pos;
            pos = gfx_text_page(&font_text, ANS_X, ANS_Y, ANS_W, ANS_H, s_ans, pos, ALIGN_LEFT, false, BLACK);
            if (pos < 0) break;
        }
        s_ans_pages = n;
    }
    // Ende der letzten Seite fuer page_ms()
    int len = strlen(s_ans) + 8;
    char *lat = malloc(len);
    s_ans_start[s_ans_pages] = 0;
    if (lat) { utf8_to_latin1(s_ans, lat, len); s_ans_start[s_ans_pages] = strlen(lat); free(lat); }
    s_ans_next_us = esp_timer_get_time() + (int64_t)page_ms(0) * 1000;
}

void ui_answer(const char *text, bool follow_up)
{
    if (!text) text = "";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    // Dieselbe Antwort noch einmal (z. B. "Rueckfrage moeglich" an/aus):
    // auf der aktuellen Seite bleiben, nicht von vorn anfangen
    bool same = s_ans_on && s_ans && !strcmp(s_ans, text);
    xSemaphoreGive(s_lock);
    begin();
    if (!same) layout_answer(text);
    s_ans_follow = follow_up;
    draw_answer_page();
    remember(REPLAY_ANSWER, false);
    end();
}

void ui_tick(void)
{
    if (!s_ans_on || s_ans_pages < 2 || esp_timer_get_time() < s_ans_next_us) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool still = s_ans_on;
    xSemaphoreGive(s_lock);
    if (!still) return;
    begin();
    if (++s_ans_page >= s_ans_pages) { s_ans_page = 0; s_ans_round++; }
    s_ans_next_us = esp_timer_get_time() + (int64_t)page_ms(s_ans_page) * 1000;
    draw_answer_page();
    end();
}

int ui_answer_pages(void) { return s_ans_on ? s_ans_pages : 0; }
bool ui_answer_last_page(void) { return !s_ans_on || s_ans_page >= s_ans_pages - 1; }

bool ui_answer_next_page(void)
{
    if (!s_ans_on || s_ans_pages < 2) return false;
    begin();
    if (++s_ans_page >= s_ans_pages) s_ans_page = 0;
    // Wer selbst blaettert, liest: 30 s Ruhe, dann wieder alle 10 s
    s_ans_round = 1;
    s_ans_next_us = esp_timer_get_time() + 30000000LL;
    draw_answer_page();
    end();
    return true;
}

void ui_error(const char *msg)
{
    s_widget = false;
    begin();
    title_bar(T("Hoppla", "Oops", "Vaya", "Oups", "Ops"));
    draw_face(FACE_SAD, 100, 84, 70);
    // Lange Meldungen in kleiner Schrift, damit das Ende nicht fehlt
    const font_t *f = gfx_text_page(&font_text, 4, 134, 192, 64, msg, 0, ALIGN_CENTER, false, BLACK) < 0 ? &font_text : &font_small;
    gfx_text_box(f, 4, 134, 192, 64, msg, ALIGN_CENTER, true, BLACK);
    end();
}

// Mittig, in kleiner Schrift, wenn es sonst ueber den Rand liefe
static void centered_fit(int y, const char *txt)
{
    bool fits = gfx_text_width(&font_text, txt) <= 192;
    gfx_text_aligned(fits ? &font_text : &font_small, fits ? y : y + 2, txt, ALIGN_CENTER, BLACK);
}

static void footer_usage(int y)
{
    const usage_t *u = usage_get();
    char line[64], cost[16];
    fmt_dollar(cost, sizeof(cost), u->cost_month);
    snprintf(line, sizeof(line), T("Fragen %d/%d  ·  %s", "Questions %d/%d  ·  %s", "Preguntas %d/%d  ·  %s", "Questions %d/%d  ·  %s", "Domande %d/%d  ·  %s"), u->questions_today, g_cfg.tageslimit, cost);
    gfx_hline(6, y - 3, 188, BLACK);
    centered_fit(y, line);
}

bool ui_is_idle(void) { return s_screen_idle; }
bool ui_frame_active(void) { return s_frame_on; }

// Kleines Akkusymbol, rechts oben (x = rechte Kante)
static void draw_battery(int xr, int y)
{
    if (!battery_present()) return;
    int pct = battery_percent();
    int w = 20, h = 10, x = xr - w - 2;
    gfx_rect(x, y, w, h, BLACK);
    gfx_fill_rect(x + w, y + 3, 2, h - 6, BLACK);           // Pluspol
    int fill = (w - 4) * pct / 100;
    if (fill > 0) gfx_fill_rect(x + 2, y + 2, fill, h - 4, BLACK);
    if (pct <= 15) {                                         // fast leer: Ausrufezeichen daneben
        gfx_fill_rect(x - 5, y, 2, 6, BLACK);
        gfx_fill_rect(x - 5, y + 8, 2, 2, BLACK);
    }
}

// ---- Termine und Listen: Kurzfassung auf dem Startbildschirm, vollstaendig auf Seiten --
#define SHEET_MAX 100
#define SHEET_BOTTOM 180
typedef struct {
    const char *title;
    bool bullets;
    int n;
    char *txt;                  // Text, in den items zeigt
    const char **items;
} sheet_t;

static void sheet_free(sheet_t *s)
{
    free(s->txt);
    free(s->items);
}

// who gilt nur fuer die Todo-Liste: TODO_GROUPED, TODO_FLAT oder eine Person
static void sheet_load(sheet_t *s, ui_sheet_t kind, int who)
{
    memset(s, 0, sizeof(*s));
    s->title = kind == SHEET_EVENTS ? T("Termine", "Appointments", "Citas", "Rendez-vous", "Appuntamenti")
             : kind == SHEET_SHOP ? LIST_SHOP_TXT : LIST_TODO_TXT;
    s->items = heap_caps_calloc(SHEET_MAX, sizeof(char *), MALLOC_CAP_SPIRAM);
    if (!s->items) return;
    if (kind == SHEET_EVENTS) {
        s->txt = heap_caps_calloc(SHEET_MAX, 64, MALLOC_CAP_SPIRAM);
        if (!s->txt) return;
        char (*lines)[64] = (char (*)[64])s->txt;
        s->n = cal_upcoming(time(NULL), lines, SHEET_MAX);
        for (int i = 0; i < s->n; i++) s->items[i] = lines[i];
        return;
    }
    s->bullets = true;
    s->txt = kind == SHEET_SHOP ? storage_read(LIST_SHOP_FILE, NULL) : todo_lines(who);
    char *save = NULL;
    for (char *l = s->txt ? strtok_r(s->txt, "\r\n", &save) : NULL; l && s->n < SHEET_MAX; l = strtok_r(NULL, "\r\n", &save)) {
        while (*l == ' ') l++;
        if (*l) s->items[s->n++] = l;
    }
}

// Mit geschuetzten Leerzeichen, damit es nicht umbricht
static void more_text(char *out, int cap, int n)
{
    snprintf(out, cap, T("+ %d weitere", "+ %d more", "+ %d más", "+ %d autres", "+ altri %d"), n);
}

// Eine Zeile auf dem Startbildschirm, rechts klein "+ 3 weitere", wenn more > 0
static void idle_row(int x, int y, const char *text, int more)
{
    int w = 194 - x;
    if (more > 0) {
        char m[32];
        more_text(m, sizeof(m), more);
        int mw = gfx_text_width(&font_small, m);
        gfx_text(&font_small, 194 - mw, y + 2, m, BLACK);
        w -= mw + 6;
    }
    gfx_text_box(&font_text, x, y, w, font_text.height, text, ALIGN_LEFT, true, BLACK);
}

// "Einkaufsliste: Milch, Brot, + 3 weitere" mit den ersten k Eintraegen
static void compact_text(const sheet_t *s, int k, char *out, int cap)
{
    int n = snprintf(out, cap, "%s:", s->title);
    for (int i = 0; i < k && n < cap; i++) n += snprintf(out + n, cap - n, "%s %s", i ? "," : "", s->items[i]);
    if (k < s->n && n < cap - 4) {
        n += snprintf(out + n, cap - n, k ? ", " : " ");
        more_text(out + n, cap - n, s->n - k);
    }
}

#define COMPACT_CAP 700
static bool compact_fits(const char *t, int lines)
{
    return gfx_text_page(&font_small, 6, 0, 188, lines * font_small.height, t, 0, ALIGN_LEFT, false, BLACK) < 0;
}

// Wie viele kleine Zeilen die ganze Liste braucht, hoechstens max
static int compact_lines(const sheet_t *s, int max)
{
    char *t = heap_caps_malloc(COMPACT_CAP, MALLOC_CAP_SPIRAM);
    if (!t) return max;
    compact_text(s, s->n, t, COMPACT_CAP);
    int l = 1;
    while (l < max && !compact_fits(t, l)) l++;
    free(t);
    return l;
}

// Zeichnet so viele Eintraege, wie in die Zeilen passen. Gibt die Hoehe zurueck.
static int compact_list(const sheet_t *s, int y, int lines)
{
    char *t = heap_caps_malloc(COMPACT_CAP, MALLOC_CAP_SPIRAM);
    if (!t) return 0;
    int k = s->n;
    do compact_text(s, k, t, COMPACT_CAP);
    while ((strlen(t) >= COMPACT_CAP - 8 || !compact_fits(t, lines)) && --k > 0);
    int h = gfx_text_box(&font_small, 6, y, 188, lines * font_small.height, t, ALIGN_LEFT, true, BLACK);
    free(t);
    return h;
}

// Verteilt die Eintraege auf Seiten und zeichnet Seite page (-1 = nur zaehlen).
// Gibt die Anzahl der Seiten zurueck.
static int sheet_layout(const sheet_t *s, int bottom, int page)
{
    char buf[160];
    int y = 32, pages = 1;
    for (int i = 0; i < s->n; i++) {
        if (s->items[i][0] == TODO_HEAD) {      // Name; darunter muss noch eine Aufgabe passen
            const int hh = font_title.height + 2;
            if (y > 32) y += 4;
            if (y + hh + font_text.height > bottom) { pages++; y = 32; }
            if (pages - 1 == page) gfx_text_box(&font_title, 6, y, 188, font_title.height, s->items[i] + 1, ALIGN_LEFT, true, BLACK);
            y += hh;
            continue;
        }
        snprintf(buf, sizeof(buf), "%s%s", s->bullets ? "· " : "", s->items[i]);
        int h = gfx_text_box(&font_text, 6, y, 188, 4 * font_text.height, buf, ALIGN_LEFT, false, BLACK);
        if (y + h > bottom) { pages++; y = 32; }
        if (pages - 1 == page) gfx_text_box(&font_text, 6, y, 188, 4 * font_text.height, buf, ALIGN_LEFT, true, BLACK);
        y += h;
    }
    return pages;
}

static void sheet_draw(const sheet_t *s, int page, int pages)
{
    title_bar(s->title);
    sheet_layout(s, pages > 1 ? SHEET_BOTTOM : 199, page);
    if (pages > 1) {
        char pg[24];
        snprintf(pg, sizeof(pg), "%d/%d", page + 1, pages);
        gfx_hline(6, 181, 188, BLACK);
        gfx_text_aligned(&font_text, 183, pg, ALIGN_CENTER, BLACK);
    }
}

// Seiten eines Blatts; 0, wenn es leer ist. Mehrere Seiten lassen unten Platz fuer "1/2".
static int sheet_pages(const sheet_t *s)
{
    if (!s->n) return 0;
    return sheet_layout(s, 199, -1) == 1 ? 1 : sheet_layout(s, SHEET_BOTTOM, -1);
}

int ui_home_index(void) { return s_home_idx; }

// Seite page der Aufgaben einer Person. idx ist die Stelle, ab der die obere Taste weiterblaettert.
static bool person_page(int who, int page, int idx)
{
    people_t p;
    people_get(&p);
    if (who >= p.n) return false;
    sheet_t s;
    sheet_load(&s, SHEET_TODO, who);
    s.title = p.name[who];
    int pages = sheet_pages(&s);
    if (page < pages) {
        begin();
        sheet_draw(&s, page, pages);
        s_home_idx = idx;
        s_who = who;
        s_who_page = page;
        s_widget = true;
        if (!page) remember(REPLAY_FRAME, false);
        end();
    }
    sheet_free(&s);
    return page < pages;
}

bool ui_home_page(int idx)
{
    if (s_who >= 0 && person_page(s_who, s_who_page + 1, s_home_idx)) return true;
    int first = 0;              // Nummer der ersten Seite dieses Blatts
    for (int k = 0; k < SHEET_COUNT; k++) {
        sheet_t s;
        sheet_load(&s, k, TODO_GROUPED);
        int pages = sheet_pages(&s);
        bool here = idx >= first && idx < first + pages;
        if (here) {
            s_widget = false;
            begin();
            sheet_draw(&s, idx - first, pages);
            s_home_idx = idx;
            end();
        }
        sheet_free(&s);
        if (here) return true;
        first += pages;
    }
    return false;
}

bool ui_show_sheet(ui_sheet_t kind)
{
    int first = 0;
    for (int k = 0; k <= (int)kind; k++) {
        sheet_t s;
        sheet_load(&s, k, TODO_GROUPED);
        int pages = sheet_pages(&s);
        if (k == (int)kind && pages) {
            begin();
            sheet_draw(&s, 0, pages);
            s_home_idx = first;
            s_widget = true;
            remember(REPLAY_FRAME, false);
            end();
        }
        sheet_free(&s);
        if (k == (int)kind) return pages > 0;
        first += pages;
    }
    return false;
}

bool ui_show_todo(int who)
{
    if (who < 0) return ui_show_sheet(SHEET_TODO);
    // Danach geht es mit der letzten Seite vor dem Verlauf weiter, also hinter der Todo-Liste
    int idx = -1;
    for (int k = 0; k < SHEET_COUNT; k++) {
        sheet_t s;
        sheet_load(&s, k, TODO_GROUPED);
        idx += sheet_pages(&s);
        sheet_free(&s);
    }
    return person_page(who, 0, idx);
}

void ui_idle(void)
{
    s_widget = false;
    sheet_t ev, shop, todo;
    sheet_load(&ev, SHEET_EVENTS, 0);
    sheet_load(&shop, SHEET_SHOP, 0);
    sheet_load(&todo, SHEET_TODO, TODO_FLAT);
    bool was_idle = s_screen_idle && !s_frame_on;   // nach einem Bild auch voll auffrischen
    begin();
    // Zurueck zum Ruhebildschirm nach einem Gespraech: einmal voll auffrischen,
    // damit von Gesicht und Antwort nichts stehen bleibt.
    if (!was_idle) s_pending_full = true;
    s_screen_idle = true;
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    char buf[64];
    if (now > 1735689600) {
        snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
        gfx_text_aligned(&font_big, 0, buf, ALIGN_CENTER, BLACK);
        draw_battery(198, 3);
        if (update_available(NULL, 0)) {        // neue Firmware: kleiner Pfeil links oben
            gfx_fill_rect(6, 2, 2, 7, BLACK);
            for (int i = 0; i < 4; i++) gfx_fill_rect(3 + i, 6 + i, 8 - 2 * i, 1, BLACK);
            gfx_fill_rect(2, 12, 10, 2, BLACK);
        }
        int tl = tools_timer_left();
        if (tl >= 60) snprintf(buf, sizeof(buf), T("Timer: noch %d Min.", "Timer: %d min left", "Temporizador: %d min", "Minuteur : %d min", "Timer: ancora %d min"), (tl + 59) / 60);
        else if (tl > 0) snprintf(buf, sizeof(buf), "%s", T("Timer: gleich fertig", "Timer: almost done", "Temporizador: ya casi", "Minuteur : presque fini", "Timer: quasi finito"));
        else lang_date(buf, sizeof(buf), t.tm_wday, t.tm_mday, t.tm_mon);
        centered_fit(52, buf);
    } else {
        gfx_text_aligned(&font_title, 14, "Schlaumeier", ALIGN_CENTER, BLACK);
    }
    gfx_hline(6, 74, 188, BLACK);

    // Naechste Termine (hoechstens 2 Zeilen), dann die Listen (erst Einkauf, dann Todo).
    // Gibt es nichts davon, das kleine Gesicht. Was nicht passt, zaehlt "+ 3 weitere";
    // vollstaendig stehen Termine und Listen auf den Seiten dahinter (ui_home_page).
    int y = 78;
    int n_ev = ev.n < 2 ? ev.n : 2;
    for (int i = 0; i < n_ev; i++) {
        idle_row(6, y, ev.items[i], i == 1 ? ev.n - 2 : 0);
        y += font_text.height;
    }
    if (n_ev && (shop.n || todo.n)) { gfx_hline(6, y + 1, 188, BLACK); y += 3; }
    if (shop.n && todo.n) {
        // Beide Listen: klein und fortlaufend. Braucht die eine wenig Platz, bekommt ihn die andere.
        int lines = (182 - y - 2) / font_small.height;
        int need0 = compact_lines(&shop, lines), need1 = compact_lines(&todo, lines);
        int l0 = lines - need1 > lines / 2 ? lines - need1 : lines / 2;
        if (l0 > need0) l0 = need0;
        int l1 = lines - l0 < need1 ? lines - l0 : need1;
        y += compact_list(&shop, y, l0);
        int gap = 181 - y - l1 * font_small.height;
        compact_list(&todo, y + (gap > 5 ? 5 : gap), l1);
    } else if (shop.n || todo.n) {
        const sheet_t *l = shop.n ? &shop : &todo;
        gfx_text(&font_title, 6, y, l->title, BLACK);
        y += font_title.height + 2;
        int rows = (182 - y) / font_text.height;
        for (int i = 0; i < l->n && i < rows; i++) {
            snprintf(buf, sizeof(buf), "· %s", l->items[i]);
            idle_row(8, y, buf, i == rows - 1 ? l->n - rows : 0);
            y += font_text.height;
        }
    } else {
        char say[48];
        snprintf(say, sizeof(say), T("Sag „%s“", "Say “%s”", "Di «%s»", "Dis « %s »", "Di’ «%s»"), wake_word_name());
        if (!n_ev) draw_face(FACE_IDLE, 100, 122, 52);
        else if (n_ev == 1) draw_face(FACE_IDLE, 100, 132, 38);
        gfx_text_aligned(&font_text, 160, say, ALIGN_CENTER, BLACK);
    }
    footer_usage(183);
    end();
    sheet_free(&ev);
    sheet_free(&shop);
    sheet_free(&todo);
}

// ---- Neue Firmware ----
void ui_update_offer(const char *version)
{
    s_widget = false;
    begin();
    char buf[48];
    title_bar(T("Update", "Update", "Actualización", "Mise à jour", "Aggiornamento"));
    draw_face(FACE_IDLE, 100, 66, 50);
    snprintf(buf, sizeof(buf), T("Version %s ist da!", "Version %s is here!", "¡Versión %s disponible!", "Version %s disponible !", "È uscita la versione %s!"), version);
    centered_fit(96, buf);
    gfx_text_box(&font_text, 4, 120, 192, 76, T("Oberen Knopf gedrückt halten: installieren. Kurz tippen: später.", "Hold the upper button to install. Tap it for later.", "Mantén el botón de arriba para instalar. Toque corto: luego.", "Maintiens le bouton du haut pour installer. Appui court : plus tard.", "Tieni premuto il tasto in alto per installare. Tocco breve: dopo."), ALIGN_CENTER, true, BLACK);
    s_offer_on = true;
    end();
}

bool ui_update_visible(void) { return s_offer_on; }

void ui_update_running(const char *version, int percent)
{
    s_widget = false;
    begin();
    char buf[48];
    title_bar(T("Update", "Update", "Actualización", "Mise à jour", "Aggiornamento"));
    draw_face(FACE_THINKING, 100, 66, 50);
    gfx_rect(14, 100, 172, 14, BLACK);
    if (percent > 0) gfx_fill_rect(16, 102, 168 * percent / 100, 10, BLACK);
    if (percent < 100) snprintf(buf, sizeof(buf), T("Ich lade Version %s.", "Loading version %s.", "Cargando la versión %s.", "Je charge la version %s.", "Carico la versione %s."), version);
    else snprintf(buf, sizeof(buf), "%s", T("Fertig, ich starte neu.", "Done, restarting.", "Listo, reinicio.", "Terminé, je redémarre.", "Fatto, riavvio."));
    centered_fit(120, buf);
    if (percent < 100) gfx_text_box(&font_text, 4, 148, 192, 50, T("Bitte nicht ausschalten.", "Please don’t switch me off.", "No me apagues, por favor.", "Ne m’éteins pas, s’il te plaît.", "Non spegnermi, per favore."), ALIGN_CENTER, true, BLACK);
    end();
}

void ui_update_done(const char *version)
{
    s_widget = false;
    begin();
    char buf[64];
    title_bar(T("Update", "Update", "Actualización", "Mise à jour", "Aggiornamento"));
    draw_face(FACE_SPEAKING, 100, 80, 62);
    snprintf(buf, sizeof(buf), T("Geschafft! Ich habe jetzt Version %s.", "Done! I’m now on version %s.", "¡Hecho! Ahora tengo la versión %s.", "C’est fait ! J’ai maintenant la version %s.", "Fatto! Ora ho la versione %s."), version);
    gfx_text_box(&font_text, 4, 128, 192, 72, buf, ALIGN_CENTER, true, BLACK);
    end();
}

void ui_limit(void)
{
    begin();
    title_bar(T("Feierabend", "That’s it", "Se acabó", "C’est fini", "Basta così"));
    draw_face(FACE_SLEEPING, 100, 80, 62);
    char buf[80];
    snprintf(buf, sizeof(buf), T("Für heute sind alle %d Fragen verbraucht. Morgen wieder!", "All %d questions for today are used up. See you tomorrow!", "Ya has usado las %d preguntas de hoy. ¡Hasta mañana!", "Les %d questions du jour sont épuisées. À demain !", "Le %d domande di oggi sono finite. A domani!"), g_cfg.tageslimit);
    gfx_text_box(&font_text, 4, 128, 192, 72, buf, ALIGN_CENTER, true, BLACK);
    end();
}

void ui_quiet(int until_hour)
{
    s_widget = false;
    begin();
    title_bar(T("Ruhe", "Quiet", "Silencio", "Silence", "Silenzio"));
    draw_face(FACE_SLEEPING, 100, 80, 62);
    char buf[120];
    snprintf(buf, sizeof(buf), T("Mikrofon aus bis %d:00 Uhr. Ein Tastendruck weckt mich.", "Microphone off until %d:00. Press a button to wake me.", "Micrófono apagado hasta las %d:00. Pulsa un botón para despertarme.", "Micro coupé jusqu’à %d h. Appuie sur un bouton pour me réveiller.", "Microfono spento fino alle %d:00. Premi un tasto per svegliarmi."), until_hour);
    gfx_text_box(&font_text, 4, 128, 192, 72, buf, ALIGN_CENTER, true, BLACK);
    end();
}

// Akku fast leer
void ui_low_battery(int pct)
{
    s_widget = false;
    begin();
    char buf[32];
    snprintf(buf, sizeof(buf), T("Akku %d %%", "Battery %d %%", "Batería %d %%", "Batterie %d %%", "Batteria %d %%"), pct);
    title_bar(buf);
    draw_face(FACE_SAD, 100, 80, 62);
    gfx_text_box(&font_text, 4, 128, 192, 72, T("Ich bin ganz müde. Bitte lade mich auf!", "I’m so tired. Please charge me!", "Estoy muy cansado. ¡Cárgame, por favor!", "Je suis tout fatigué. Recharge-moi, s’il te plaît !", "Sono stanchissimo. Ricaricami, per favore!"), ALIGN_CENTER, true, BLACK);
    end();
}

// Werksreset per Tasten: Warnung mit Countdown
void ui_reset_countdown(int s)
{
    s_widget = false;
    begin();
    title_bar(T("Werksreset", "Factory reset", "Restablecer", "Réinitialiser", "Ripristino"));
    gfx_text_box(&font_text, 4, 34, 192, 60, T("Gleich vergesse ich alles: WLAN, Keys, Notizen, Bilder.", "I’m about to forget everything: Wi-Fi, keys, notes, pictures.", "Voy a olvidarlo todo: wifi, claves, notas, imágenes.", "Je vais tout oublier : Wi-Fi, clés, notes, images.", "Sto per dimenticare tutto: Wi-Fi, chiavi, note, immagini."), ALIGN_CENTER, true, BLACK);
    char num[8];
    snprintf(num, sizeof(num), "%d", s);
    gfx_text_aligned(&font_big, 98, num, ALIGN_CENTER, BLACK);
    gfx_text_box(&font_text, 4, 160, 192, 38, T("Loslassen bricht ab.", "Let go to cancel.", "Suelta para cancelar.", "Relâche pour annuler.", "Lascia per annullare."), ALIGN_CENTER, true, BLACK);
    end();
}

void ui_reset_running(void)
{
    s_widget = false;
    begin();
    s_pending_full = true;
    title_bar(T("Werksreset", "Factory reset", "Restablecer", "Réinitialiser", "Ripristino"));
    draw_face(FACE_SLEEPING, 100, 80, 62);
    gfx_text_box(&font_text, 4, 128, 192, 72, T("Ich vergesse gerade alles. Bitte nicht ausschalten.", "I’m forgetting everything. Please don’t switch me off.", "Lo estoy olvidando todo. No me apagues, por favor.", "J’oublie tout. Ne m’éteins pas, s’il te plaît.", "Sto dimenticando tutto. Non spegnermi, per favore."), ALIGN_CENTER, true, BLACK);
    end();
}

// Vor dem Ausschalten: grosses schlafendes Gesicht, bleibt auf dem E-Paper stehen
void ui_sleep(void)
{
    s_widget = false;
    begin();
    s_pending_full = true;
    draw_face(FACE_SLEEPING, 96, 80, 94);
    gfx_text_aligned(&font_title, 150, T("Gute Nacht!", "Good night!", "¡Buenas noches!", "Bonne nuit !", "Buonanotte!"), ALIGN_CENTER, BLACK);
    centered_fit(176, T("Einschalten: Power-Taste", "To switch on: power button", "Encender: botón de power", "Allumer : bouton power", "Accendere: tasto power"));
    end();
}

// Wartet, bis das zuletzt gezeichnete Bild wirklich auf dem Display ist
void ui_wait_shown(int timeout_ms)
{
    uint32_t want = s_req_seq;
    for (int t = 0; t < timeout_ms && (int32_t)(s_done_seq - want) < 0; t += 20) vTaskDelay(pdMS_TO_TICKS(20));
}

// ---- Visualisierungen -------------------------------------------------------
bool ui_widget_active(void) { return s_widget; }
void ui_widget_release(void) { s_widget = false; }

void ui_show_text(const char *title, const char *text)
{
    begin();
    title_bar(title && title[0] ? title : "Schlaumeier");
    if (!text) text = "";
    const font_t *f = gfx_text_page(&font_text, 6, 32, 188, 166, text, 0, ALIGN_LEFT, false, BLACK) < 0 ? &font_text : &font_small;
    gfx_text_box(f, 6, 32, 188, 166, text, ALIGN_LEFT, true, BLACK);
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

// Foto: Graustufenbild (8 Bit) einpassen, Kontrast strecken und mit
// Atkinson-Rasterung in Schwarzweiss umsetzen. Atkinson laesst helle und dunkle
// Flaechen ruhiger als Floyd-Steinberg, das sieht auf E-Paper sauberer aus.
#define IMG_Y 29
void ui_show_image(const char *title, const uint8_t *gray, int w, int h)
{
    int aw = GFX_W, ah = GFX_H - IMG_Y;
    // Massstab: ganz hineinpassen
    int ow = aw, oh = h * aw / w;
    if (oh > ah) { oh = ah; ow = w * ah / h; }
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;
    int16_t *px = heap_caps_malloc(ow * oh * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!px) return;
    // Verkleinern per Mittelwert ueber das Quellrechteck (vergroessern: naechster Punkt)
    for (int y = 0; y < oh; y++) {
        int y0 = y * h / oh, y1 = (y + 1) * h / oh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < ow; x++) {
            int x0 = x * w / ow, x1 = (x + 1) * w / ow;
            if (x1 <= x0) x1 = x0 + 1;
            int sum = 0, cnt = 0;
            for (int yy = y0; yy < y1 && yy < h; yy++)
                for (int xx = x0; xx < x1 && xx < w; xx++) { sum += gray[yy * w + xx]; cnt++; }
            px[y * ow + x] = cnt ? sum / cnt : 255;
        }
    }
    // Kontrast: 2 % dunkelste -> schwarz, 2 % hellste -> weiss
    int hist[256] = { 0 }, n = ow * oh;
    for (int i = 0; i < n; i++) hist[px[i]]++;
    int lo = 0, hi = 255, acc = 0;
    while (lo < 255 && (acc += hist[lo]) < n / 50) lo++;
    acc = 0;
    while (hi > 0 && (acc += hist[hi]) < n / 50) hi--;
    if (hi - lo < 32) { lo = 0; hi = 255; }
    for (int i = 0; i < n; i++) {
        int v = (px[i] - lo) * 255 / (hi - lo);
        px[i] = v < 0 ? 0 : v > 255 ? 255 : v;
    }
    s_widget = true;
    begin();
    s_pending_full = true;   // Fotos voll auffrischen, sonst bleiben Schatten
    title_bar(title && title[0] ? title : T("Bild", "Picture", "Imagen", "Image", "Immagine"));
    int ox = (aw - ow) / 2, oy = IMG_Y + (ah - oh) / 2;
    for (int y = 0; y < oh; y++) {
        for (int x = 0; x < ow; x++) {
            int old = px[y * ow + x];
            int nv = old < 128 ? 0 : 255;
            int e = (old - nv) / 8;
            gfx_pixel(ox + x, oy + y, nv ? WHITE : BLACK);
            if (x + 1 < ow) px[y * ow + x + 1] += e;
            if (x + 2 < ow) px[y * ow + x + 2] += e;
            if (y + 1 < oh) {
                if (x > 0) px[(y + 1) * ow + x - 1] += e;
                px[(y + 1) * ow + x] += e;
                if (x + 1 < ow) px[(y + 1) * ow + x + 1] += e;
            }
            if (y + 2 < oh) px[(y + 2) * ow + x] += e;
        }
    }
    remember(REPLAY_FRAME, true);
    end();
    free(px);
}

// Eigenes Bild, von der Einrichtungsseite schon gerastert: fuellt das ganze Display.
// Im Bilderrahmen zaehlt es als Ruhebildschirm und kommt nicht in den Verlauf.
void ui_show_picture(const uint8_t *frame, bool idle)
{
    s_widget = !idle;
    begin();
    s_pending_full = true;
    memcpy(gfx_buffer(), frame, EPD_BUF_SIZE);
    if (idle) { s_screen_idle = true; s_frame_on = true; }
    else remember(REPLAY_FRAME, true);
    end();
}

void ui_show_number(const char *title, const char *number, const char *unit, const char *text)
{
    begin();
    title_bar(title && title[0] ? title : T("Ergebnis", "Result", "Resultado", "Résultat", "Risultato"));
    const font_t *f = gfx_text_width(&font_big, number) <= 196 ? &font_big : &font_title;
    gfx_text_aligned(f, 40, number, ALIGN_CENTER, BLACK);
    if (unit && unit[0]) gfx_text_aligned(&font_title, 92, unit, ALIGN_CENTER, BLACK);
    if (text && text[0]) gfx_text_box(&font_text, 6, 122, 188, 76, text, ALIGN_CENTER, true, BLACK);
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

void ui_show_list(const char *title, const char **items, int n)
{
    begin();
    title_bar(title && title[0] ? title : LIST_SHOP_TXT);
    int y = 32;
    char buf[160];
    for (int i = 0; i < n && y + font_text.height <= 200; i++) {
        snprintf(buf, sizeof(buf), "· %s", items[i]);
        int h = gfx_text_box(&font_text, 6, y, 188, 2 * font_text.height, buf, ALIGN_LEFT, true, BLACK);
        y += h ? h : font_text.height;
    }
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

// UTF-8-Text so kuerzen, dass er in maxw Pixel passt (endet dann mit ".")
static void fit_text(const font_t *f, const char *in, int maxw, char *out, int cap)
{
    snprintf(out, cap, "%s", in);
    int len = strlen(out);
    while (len > 1 && gfx_text_width(f, out) > maxw) {
        len--;
        while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80) len--;   // UTF-8-Grenze
        while (len > 0 && (out[len - 1] == ' ' || out[len - 1] == ',' || out[len - 1] == '.')) len--;
        out[len] = '.';
        out[len + 1] = 0;
    }
}

// ---- Tabelle ------------------------------------------------------------------
#define TBL_COLS 7
#define TBL_X    4
#define TBL_W    (GFX_W - 2 * TBL_X)
typedef struct { char c[TBL_COLS][40]; int n; bool mark, rule, head, own; } tbl_row_t;   // own: eigene Aufteilung

// "2027-02-01" und "01.02.2027" werden zu "1.2.", das Jahr steht nur da, wenn der Tag weit weg ist
static void tbl_date(char *t)
{
    int d, m, y, used = 0;
    if (!(sscanf(t, "%4d-%2d-%2d%n", &y, &m, &d, &used) == 3 && used == 10) &&
        !(sscanf(t, "%2d.%2d.%4d%n", &d, &m, &y, &used) == 3 && y >= 1000)) return;
    if (t[used] || d < 1 || d > 31 || m < 1 || m > 12) return;
    time_t now = time(NULL);
    struct tm n;
    localtime_r(&now, &n);
    int away = (y - n.tm_year - 1900) * 12 + m - n.tm_mon - 1;      // Monate
    bool far = away < -6 || away > 11;
    if (lang() == LANG_DE) snprintf(t, 40, far ? "%d.%d.%d" : "%d.%d.", d, m, y);
    else snprintf(t, 40, far ? "%d/%d/%d" : "%d/%d", d, m, y);
}

static void tbl_split(const char *in, tbl_row_t *r)
{
    while (*in == ' ') in++;
    if (*in == '>') { r->mark = true; in++; }
    if (!strcmp(in, "-") || !strcmp(in, "---")) { r->rule = true; return; }
    for (;;) {
        size_t len = strcspn(in, "|");
        const char *a = in, *b = in + len;
        while (a < b && *a == ' ') a++;
        while (b > a && b[-1] == ' ') b--;
        size_t l = b - a;
        if (l > sizeof(r->c[0]) - 1) {
            l = sizeof(r->c[0]) - 1;
            while (l && ((unsigned char)a[l] & 0xC0) == 0x80) l--;   // UTF-8-Grenze
        }
        memcpy(r->c[r->n], a, l);
        r->c[r->n][l] = 0;
        tbl_date(r->c[r->n++]);
        if (!in[len] || r->n == TBL_COLS) return;
        in += len + 1;
    }
}

static bool tbl_numeric(const char *t)
{
    return strspn(t, "0123456789.,:+-% ") == strlen(t);
}

// Die KI schiebt die hervorgehobene Zeile gern nach vorn. Sind die uebrigen Nummern in der
// ersten Spalte aufsteigend, kommt sie zurueck an ihren Platz.
static void tbl_sort_mark(tbl_row_t *r, int from, int nr)
{
    int to = from, m = -1, last = -1, at = -1;
    while (to < nr && !r[to].rule && r[to].c[0][0] && strspn(r[to].c[0], "0123456789.") == strlen(r[to].c[0])) to++;
    for (int i = from; i < to; i++) if (r[i].mark) { if (m >= 0) return; m = i; }
    if (m < 0) return;
    for (int i = from; i < to; i++) {
        if (i == m) continue;
        int v = atoi(r[i].c[0]);
        if (v <= last) return;
        last = v;
        if (at < 0 && v > atoi(r[m].c[0])) at = i;
    }
    if (at < 0) at = to;
    if (at > m) at--;
    tbl_row_t *t = heap_caps_malloc(sizeof(*t), MALLOC_CAP_SPIRAM);
    if (!t) return;
    *t = r[m];
    if (at > m) memmove(&r[m], &r[m + 1], (at - m) * sizeof(*r));
    else memmove(&r[at + 1], &r[at], (m - at) * sizeof(*r));
    r[at] = *t;
    free(t);
}

// Zusatzzeile: die letzte Zelle steht rechts, alles davor zusammen links ("Kiel - Bremen   2:3").
// Passt das nicht, wird nur diese Zeile kleiner, erst danach wird gekuerzt.
static void tbl_own_row(const font_t *f, const tbl_row_t *r, int y, int col)
{
    char left[180] = "", out[180];
    const char *right = r->n > 1 ? r->c[r->n - 1] : "";
    for (int k = 0, n = 0; k < r->n - (r->n > 1); k++)
        if (r->c[k][0]) n += snprintf(left + n, sizeof(left) - n, "%s%s", n ? " - " : "", r->c[k]);
    int dy = 0, rw = right[0] ? gfx_text_width(f, right) + 8 : 0;
    if (f != &font_small && gfx_text_width(f, left) + rw > TBL_W) {
        dy = f->height - font_small.height;
        f = &font_small;
        rw = right[0] ? gfx_text_width(f, right) + 8 : 0;
    }
    int max = TBL_W - rw < 40 ? 40 : TBL_W - rw;
    fit_text(f, left, max, out, sizeof(out));
    gfx_text(f, TBL_X, y + dy / 2, out, col);
    fit_text(f, right, TBL_W - 40, out, sizeof(out));
    gfx_text(f, TBL_X + TBL_W - gfx_text_width(f, out), y + dy / 2, out, col);
}

// Zu breit, aber wenige Zeilen: je Eintrag die erste Spalte gross und darunter die uebrigen.
// false = passt auch so nicht
static bool tbl_stacked(const char *title, const tbl_row_t *r, int nr, int cols)
{
    int h = 32, n = 0;
    const int step = font_text.height + font_small.height + 6;
    for (int i = 0; i < nr; i++) {
        if (r[i].own || r[i].rule) return false;
        if (!r[i].head) { h += step; n++; }
    }
    if (cols < 2 || !n || h - 6 > GFX_H) return false;
    begin();
    title_bar(title);
    int y = 34;
    for (int i = 0; i < nr; i++) {
        if (r[i].head) continue;
        char rest[200] = "", out[200];
        for (int k = 1, o = 0; k < cols; k++)
            if (r[i].c[k][0] && o < (int)sizeof(rest)) o += snprintf(rest + o, sizeof(rest) - o, "%s%s", o ? " – " : "", r[i].c[k]);
        int col = r[i].mark ? WHITE : BLACK;
        if (r[i].mark) gfx_fill_rect(0, y - 1, GFX_W, step - 3, BLACK);
        const font_t *f = gfx_text_width(&font_text, r[i].c[0]) <= TBL_W ? &font_text : &font_small;
        fit_text(f, r[i].c[0], TBL_W, out, sizeof(out));
        gfx_text(f, TBL_X, y + (font_text.height - f->height) / 2, out, col);
        fit_text(&font_small, rest, TBL_W - 10, out, sizeof(out));
        gfx_text(&font_small, TBL_X + 10, y + font_text.height, out, col);
        y += step;
    }
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
    return true;
}

void ui_show_table(const char *title, const char *head, const char **rows, int n)
{
    tbl_row_t *r = heap_caps_calloc(TABLE_ROWS, sizeof(tbl_row_t), MALLOC_CAP_SPIRAM);
    if (!r) return;
    int nr = 0, cols = 1, rules = 0;
    if (head && head[0]) { tbl_split(head, &r[0]); r[0].head = true; r[0].mark = false; nr = 1; }
    for (int i = 0; i < n && nr < TABLE_ROWS; i++) tbl_split(rows[i], &r[nr++]);
    for (int i = 0; i < nr; i++) {
        if (r[i].n > cols) cols = r[i].n;
        rules += r[i].rule;
    }
    tbl_sort_mark(r, nr && r[0].head ? 1 : 0, nr);
    // Stehen vorn sonst Nummern, ist eine Zeile mit Text am Anfang keine Tabellenzeile, sondern
    // eine Zusatzzeile ("Letztes Spiel|Kiel|2:3"): sie bekommt eine eigene Aufteilung.
    int nums = 0, words = 0;
    for (int i = 0; i < nr; i++)
        if (!r[i].head && r[i].n == cols && r[i].c[0][0]) tbl_numeric(r[i].c[0]) ? nums++ : words++;
    for (int i = 0; i < nr; i++)
        r[i].own = r[i].n < cols || (cols > 1 && !r[i].head && nums > words && r[i].c[0][0] && !tbl_numeric(r[i].c[0]));
    // Fehlt davor der Trennstrich, kommt er dazu
    for (int i = 1; i < nr && nums > words && nr < TABLE_ROWS && !rules; i++) {
        if (!r[i].own || r[i].n < 2 || r[i - 1].own || r[i - 1].head) continue;
        memmove(&r[i + 1], &r[i], (nr - i) * sizeof(*r));
        memset(&r[i], 0, sizeof(*r));
        r[i].rule = true;
        nr++; rules++;
    }
    bool num[TBL_COLS];
    int texts = 0;
    for (int c = 0; c < cols; c++) {
        bool all = true, any = false;
        for (int i = 0; i < nr; i++) {
            if (r[i].head || r[i].own || !r[i].c[c][0]) continue;
            any = true;
            if (!tbl_numeric(r[i].c[c])) all = false;
        }
        num[c] = any && all;
        texts += !num[c];
    }
    // Grosse Schrift, wenn alles hineinpasst, sonst kleine, sonst die breiteste Spalte kuerzen
    const font_t *f = &font_text;
    const int gap = cols > 4 ? 5 : 8;
    int w[TBL_COLS], sum;
    for (;;) {
        sum = gap * (cols - 1);
        for (int c = 0; c < cols; c++) {
            w[c] = 0;
            for (int i = 0; i < nr; i++) {
                int tw = !r[i].own ? gfx_text_width(f, r[i].c[c]) : 0;
                if (tw > w[c]) w[c] = tw;
            }
            sum += w[c];
        }
        int h = 32 + (nr - rules) * f->height + rules * 5 + (r[0].head ? 3 : 0);
        if (f == &font_small || (sum <= TBL_W && h <= GFX_H)) break;
        f = &font_small;
    }
    if (!title || !title[0]) title = T("Tabelle", "Table", "Tabla", "Tableau", "Tabella");
    if (sum > TBL_W && tbl_stacked(title, r, nr, cols)) { free(r); return; }
    while (sum > TBL_W) {
        int wide = 0;
        for (int c = 1; c < cols; c++) if (w[c] > w[wide]) wide = c;
        w[wide]--; sum--;
    }
    // Restlichen Platz an die Textspalten, damit die Zahlen rechts buendig stehen
    for (int c = 0, left = TBL_W - sum, t = texts; c < cols && t; c++)
        if (!num[c]) { int add = left / t--; w[c] += add; left -= add; }

    begin();
    title_bar(title);
    int y = 32;
    for (int i = 0; i < nr && y + (r[i].rule ? 5 : f->height) <= GFX_H; i++) {
        if (r[i].rule) { gfx_hline(TBL_X, y + 2, TBL_W, BLACK); y += 5; continue; }
        int col = r[i].mark ? WHITE : BLACK;
        if (r[i].mark) gfx_fill_rect(0, y, GFX_W, f->height, BLACK);
        char out[180];
        if (r[i].own) {
            tbl_own_row(f, &r[i], y, col);
        } else for (int k = 0, x = TBL_X; k < cols; x += w[k++] + gap) {
            fit_text(f, r[i].c[k], w[k], out, sizeof(out));
            gfx_text(f, num[k] ? x + w[k] - gfx_text_width(f, out) : x, y, out, col);
        }
        y += f->height;
        if (r[i].head) { gfx_hline(TBL_X, y, TBL_W, BLACK); y += 3; }
    }
    free(r);
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

// ---- Abfahrten ----------------------------------------------------------------
// Breite der Linienkaestchen: fuer alle Zeilen gleich, damit die Ziele buendig stehen
static int dep_box_w(const dep_board_t *b, int rows)
{
    int bw = 34;
    for (int i = 0; i < b->n && i < rows; i++) {
        int w = gfx_text_width(&font_text, b->r[i].line) + 6;
        if (w > bw) bw = w;
    }
    return bw > 60 ? 60 : bw;
}

static int dep_row(const dep_row_t *r, int y, int bw)
{
    // Linie weiss auf schwarz, wie auf dem Haltestellenschild
    gfx_fill_rect(4, y, bw, 19, BLACK);
    char ln[12];
    fit_text(&font_text, r->line, bw - 4, ln, sizeof(ln));
    gfx_text(&font_text, 4 + (bw - gfx_text_width(&font_text, ln)) / 2, y + 1, ln, WHITE);

    // Zeit rechts: "12 min" mit kleinem "min", damit fuers Ziel mehr Platz bleibt
    int ww;
    int wl = strlen(r->when);
    if (r->cancelled) {
        const char *ca = T("fällt aus", "cancelled", "cancelado", "supprimé", "soppresso");
        ww = gfx_text_width(&font_small, ca);
        gfx_text(&font_small, 196 - ww, y + 3, ca, BLACK);
    } else if (wl > 4 && !strcmp(r->when + wl - 4, " min")) {
        char num[8];
        snprintf(num, sizeof(num), "%.*s", wl - 4, r->when);
        int mw = gfx_text_width(&font_small, "min");
        int nw = gfx_text_width(&font_text, num);
        ww = nw + 2 + mw;
        gfx_text(&font_text, 196 - ww, y + 1, num, BLACK);
        gfx_text(&font_small, 196 - mw, y + 3, "min", BLACK);
    } else {
        ww = gfx_text_width(&font_text, r->when);
        gfx_text(&font_text, 196 - ww, y + 1, r->when, BLACK);
    }

    int dx = 4 + bw + 4;
    char d[64];
    fit_text(&font_text, r->dest, 196 - ww - 5 - dx, d, sizeof(d));
    int dw = gfx_text(&font_text, dx, y + 1, d, BLACK);
    if (r->cancelled) gfx_hline(dx, y + 10, dw, BLACK);   // durchgestrichen
    return 20;
}

void dep_format_when(dep_row_t *r, time_t now)
{
    bool clock_ok = now > 1700000000;   // Uhr per Internet gestellt?
    int min = clock_ok && r->t ? (int)((r->t - now + 30) / 60) : -1;
    if (min < 0) snprintf(r->when, sizeof(r->when), "%s", r->clock);
    else if (min == 0) snprintf(r->when, sizeof(r->when), "%s", T("jetzt", "now", "ahora", "départ", "ora"));
    else if (min < 60) snprintf(r->when, sizeof(r->when), "%d min", min);
    else snprintf(r->when, sizeof(r->when), "%s", r->clock);
}

// Gezeigte Tafel: wird jede Minute neu berechnet und gezeichnet
static EXT_RAM_BSS_ATTR dep_board_t s_dep[3];   // PSRAM: interner RAM ist knapp
static int s_dep_n;
static int s_dep_min = -1;

void ui_show_departures(const dep_board_t *b, int n)
{
    if (n < 1) return;
    if (n > 3) n = 3;
    begin();
    if (b != s_dep) memcpy(s_dep, b, n * sizeof(dep_board_t));
    s_dep_n = n;
    // Abgefahrenes raus, Minuten neu
    time_t now = time(NULL);
    s_dep_min = (int)(now / 60);
    for (int k = 0; k < n; k++) {
        dep_board_t *d = &s_dep[k];
        int m = 0;
        for (int i = 0; i < d->n; i++) {
            dep_row_t *r = &d->r[i];
            if (now > 1700000000 && r->t && r->t < now - 30) continue;
            dep_format_when(r, now);
            if (m != i) d->r[m] = *r;
            m++;
        }
        d->n = m;
    }
    if (n == 1) {
        title_bar(s_dep[0].name[0] ? s_dep[0].name : T("Abfahrten", "Departures", "Salidas", "Départs", "Partenze"));
        int y = 31;
        if (!s_dep[0].n) gfx_text_box(&font_text, 6, 60, 188, 60, T("Gerade keine Abfahrten.", "No departures right now.", "Ahora no hay salidas.", "Aucun départ pour le moment.", "Nessuna partenza al momento."), ALIGN_CENTER, true, BLACK);
        int bw = dep_box_w(&s_dep[0], DEP_ROWS);
        for (int i = 0; i < s_dep[0].n && y + 19 <= 200; i++) y += dep_row(&s_dep[0].r[i], y, bw);
    } else {
        // mehrere Haltestellen untereinander, je mit kleiner Ueberschrift
        int rows = n == 2 ? 4 : 2;
        int y = 1;
        for (int k = 0; k < n; k++) {
            const dep_board_t *d = &s_dep[k];
            char t[64];
            fit_text(&font_small, d->name, 192, t, sizeof(t));
            gfx_text(&font_small, 4, y, t, BLACK);
            gfx_hline(4, y + 15, 192, BLACK);
            y += 18;
            if (!d->n) { gfx_text(&font_small, 4, y + 2, T("keine Abfahrten", "no departures", "sin salidas", "aucun départ", "nessuna partenza"), BLACK); y += 20 * rows; }
            else {
                int i = 0;
                int bw = dep_box_w(d, rows);
                for (; i < d->n && i < rows; i++) y += dep_row(&d->r[i], y, bw);
                y += 20 * (rows - i);
            }
            y += 4;
        }
    }
    s_widget = true;
    s_dep_on = true;
    remember(REPLAY_DEPARTURES, false);
    end();
}

static void hhmm(time_t t, char *out, size_t cap)
{
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, cap, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

// Haltestellenname fuers schmale Display: ohne "S+U" davor und "Bhf" dahinter
static void short_stop(const char *name, char *out, size_t cap)
{
    const char *p = !strncmp(name, "S+U ", 4) ? name + 4 : !strncmp(name, "S ", 2) || !strncmp(name, "U ", 2) ? name + 2 : name;
    snprintf(out, cap, "%s", p);
    size_t n = strlen(out);
    if (n > 4 && !strcmp(out + n - 4, " Bhf")) out[n - 4] = 0;
}

void ui_show_route(const route_t *r)
{
    if (r->n < 1) return;
    const route_trip_t *t = &r->trip[0];
    begin();
    char a[8], b[8], buf[80], name[48], fit[64];
    short_stop(r->to, name, sizeof(name));
    title_bar(name);
    hhmm(t->dep, a, sizeof(a));
    hhmm(t->arr, b, sizeof(b));
    snprintf(buf, sizeof(buf), "%s–%s", a, b);
    gfx_text(&font_title, 4, 32, buf, BLACK);
    int min = (int)((t->arr - t->dep + 30) / 60);
    if (min < 100) snprintf(buf, sizeof(buf), "%d min", min);
    else snprintf(buf, sizeof(buf), "%d:%02d h", min / 60, min % 60);
    gfx_text(&font_small, 196 - gfx_text_width(&font_small, buf), 38, buf, BLACK);

    // Teilstrecken: Fahrten zweizeilig mit Ausstieg. Reicht der Platz nicht, fallen erst die
    // Fusswege weg, dann der Ausstieg.
    int rides = 0, bw = 34;
    for (int i = 0; i < t->n; i++) {
        if (!t->leg[i].line[0]) continue;
        rides++;
        int w = gfx_text_width(&font_text, t->leg[i].line) + 6;
        if (w > bw) bw = w > 60 ? 60 : w;
    }
    int bottom = r->n > 1 ? 176 : 200, y = 59, walks = t->n - rides;
    bool two = rides * 37 <= bottom - y;
    if (two && rides * 37 + walks * 20 > bottom - y) walks = 0;
    if (!two && t->n * 20 > bottom - y) walks = 0;
    for (int i = 0; i < t->n; i++) {
        const route_leg_t *l = &t->leg[i];
        int x = 4 + bw + 5;
        if (!l->line[0]) {
            if (!walks) continue;
            if (y + 18 > bottom) break;
            snprintf(buf, sizeof(buf), T("%d min zu Fuß", "%d min walk", "%d min a pie", "%d min à pied", "%d min a piedi"), (int)((l->arr - l->dep + 30) / 60));
            gfx_text(&font_small, x, y + 2, buf, BLACK);
            y += 20;
            continue;
        }
        if (y + 18 > bottom) break;
        gfx_fill_rect(4, y, bw, 18, BLACK);
        const font_t *f = gfx_text_width(&font_text, l->line) <= bw - 4 ? &font_text : &font_small;
        fit_text(f, l->line, bw - 2, fit, sizeof(fit));
        gfx_text(f, 4 + (bw - gfx_text_width(f, fit)) / 2, y + (f == &font_text ? 0 : 2), fit, WHITE);
        hhmm(l->dep, a, sizeof(a));
        x += gfx_text(&font_text, x, y, a, BLACK) + 5;
        short_stop(l->from, name, sizeof(name));
        fit_text(&font_small, name, 198 - x, fit, sizeof(fit));
        gfx_text(&font_small, x, y + 2, fit, BLACK);
        if (two) {
            short_stop(l->to, name, sizeof(name));
            snprintf(buf, sizeof(buf), "%s %s", T("bis", "to", "a", "à", "a"), name);
            fit_text(&font_small, buf, 198 - (4 + bw + 5), fit, sizeof(fit));
            gfx_text(&font_small, 4 + bw + 5, y + 18, fit, BLACK);
        }
        y += two ? 37 : 20;
    }
    if (r->n > 1) {
        int n = snprintf(buf, sizeof(buf), "%s", r->arrive ? T("Oder früher", "Or earlier", "O antes", "Ou plus tôt", "O prima")
                                                                      : T("Danach", "Then", "Luego", "Ensuite", "Poi"));
        for (int i = 1; i < r->n; i++) {
            hhmm(r->trip[i].dep, a, sizeof(a));
            n += snprintf(buf + n, sizeof(buf) - n, "%s %s", i > 1 ? "," : "", a);
        }
        gfx_hline(6, 178, 188, BLACK);
        gfx_text_aligned(&font_small, 182, buf, ALIGN_CENTER, BLACK);
    }
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

void ui_departures_tick(time_t now)
{
    if (!s_dep_on || now < 1700000000 || (int)(now / 60) == s_dep_min) return;
    ui_show_departures(s_dep, s_dep_n);
}

void ui_set_departures_query(const char *stop, const char *line)
{
    snprintf(s_dep_q_stop, sizeof(s_dep_q_stop), "%s", stop ? stop : "");
    snprintf(s_dep_q_line, sizeof(s_dep_q_line), "%s", line ? line : "");
}

int ui_history_count(void) { return s_hist_n; }

ui_replay_t ui_history_kind(int i)
{
    return i >= 0 && i < s_hist_n ? s_hist[i].kind : REPLAY_NONE;
}

void ui_history_query(int i, const char **stop, const char **line)
{
    *stop = i >= 0 && i < s_hist_n ? s_hist[i].dep_stop : "";
    *line = i >= 0 && i < s_hist_n ? s_hist[i].dep_line : "";
}

void ui_history_freeze(bool on) { s_hist_frozen = on; }

bool ui_history_show(int i)
{
    if (i < 0 || i >= s_hist_n || s_hist[i].kind == REPLAY_NONE) return false;
    hist_entry_t *h = &s_hist[i];
    bool was = s_hist_frozen;
    s_hist_frozen = true;
    if (h->kind == REPLAY_ANSWER && h->text) {
        ui_answer(h->text, false);     // neu umbrechen, damit wieder geblaettert werden kann
    } else if (h->frame) {
        begin();
        memcpy(gfx_buffer(), h->frame, EPD_BUF_SIZE);
        if (h->full) s_pending_full = true;
        end();
    }
    s_hist_frozen = was;
    return true;
}

// ---- Verlauf im Speicher ------------------------------------------------------
// Je Anzeige eine Datei anzeigen/<Nummer % 10>.bin: Kopf, Bild (5000 Bytes), Text.
#define HIST_MAGIC 0x5A4E4131u   // "1ANZ"
typedef struct {
    uint32_t magic, seq;
    uint8_t kind, full;
    uint16_t text_len;
    char dep_stop[64], dep_line[16];
} hist_file_t;

static void hist_file_name(uint32_t seq, char *out, int cap)
{
    snprintf(out, cap, "anzeigen/%u.bin", (unsigned)(seq % HIST_N));
}

void ui_history_load(void)
{
    hist_entry_t tmp[HIST_N];
    int n = 0;
    for (int slot = 0; slot < HIST_N; slot++) {
        char name[32];
        hist_file_name(slot, name, sizeof(name));
        size_t len = 0;
        char *buf = storage_read(name, &len);
        if (!buf) continue;
        hist_file_t hd;
        bool ok = len >= sizeof(hd) + EPD_BUF_SIZE;
        if (ok) {
            memcpy(&hd, buf, sizeof(hd));
            ok = hd.magic == HIST_MAGIC && hd.seq % HIST_N == (uint32_t)slot &&
                 hd.kind > REPLAY_NONE && hd.kind <= REPLAY_DEPARTURES &&
                 len >= sizeof(hd) + EPD_BUF_SIZE + hd.text_len;
        }
        if (ok) {
            hist_entry_t *e = &tmp[n];
            memset(e, 0, sizeof(*e));
            e->kind = hd.kind;
            e->seq = hd.seq;
            e->full = hd.full;
            memcpy(e->dep_stop, hd.dep_stop, sizeof(e->dep_stop));
            memcpy(e->dep_line, hd.dep_line, sizeof(e->dep_line));
            e->dep_stop[sizeof(e->dep_stop) - 1] = e->dep_line[sizeof(e->dep_line) - 1] = 0;
            e->frame = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_SPIRAM);
            if (e->frame) memcpy(e->frame, buf + sizeof(hd), EPD_BUF_SIZE);
            if (hd.kind == REPLAY_ANSWER) {
                e->text = heap_caps_malloc(hd.text_len + 1, MALLOC_CAP_SPIRAM);
                if (e->text) { memcpy(e->text, buf + sizeof(hd) + EPD_BUF_SIZE, hd.text_len); e->text[hd.text_len] = 0; }
            }
            if (e->frame) n++;
            else free(e->text);
        }
        free(buf);
    }
    // neueste zuerst
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (tmp[b].seq > tmp[a].seq) { hist_entry_t t = tmp[a]; tmp[a] = tmp[b]; tmp[b] = t; }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_hist, tmp, n * sizeof(hist_entry_t));
    s_hist_n = n;
    s_hist_seq = n ? s_hist[0].seq : 0;
    xSemaphoreGive(s_lock);
    ESP_LOGI("ui", "%d Anzeigen aus dem Verlauf geladen", n);
}

void ui_history_flush(void)
{
    for (int i = 0; i < s_hist_n; i++) {
        if (!s_hist[i].dirty) continue;
        // Unter der Sperre kopieren, ausserhalb schreiben (der Flash ist langsam)
        xSemaphoreTake(s_lock, portMAX_DELAY);
        hist_entry_t *e = &s_hist[i];
        size_t tl = e->kind == REPLAY_ANSWER && e->text ? strlen(e->text) : 0;
        if (tl > 60000) tl = 60000;
        size_t len = sizeof(hist_file_t) + EPD_BUF_SIZE + tl;
        uint8_t *blob = e->frame ? heap_caps_malloc(len, MALLOC_CAP_SPIRAM) : NULL;
        uint32_t seq = e->seq;
        if (blob) {
            hist_file_t hd = { .magic = HIST_MAGIC, .seq = e->seq, .kind = e->kind, .full = e->full, .text_len = tl };
            memcpy(hd.dep_stop, e->dep_stop, sizeof(hd.dep_stop));
            memcpy(hd.dep_line, e->dep_line, sizeof(hd.dep_line));
            memcpy(blob, &hd, sizeof(hd));
            memcpy(blob + sizeof(hd), e->frame, EPD_BUF_SIZE);
            if (tl) memcpy(blob + sizeof(hd) + EPD_BUF_SIZE, e->text, tl);
        }
        e->dirty = false;
        xSemaphoreGive(s_lock);
        if (!blob) continue;
        char name[32];
        hist_file_name(seq, name, sizeof(name));
        if (!storage_write_bin(name, blob, len)) ESP_LOGW("ui", "Verlauf: %s nicht geschrieben", name);
        free(blob);
    }
}


void ui_show_bars(const char *title, const char **labels, const float *values, int n)
{
    begin();
    title_bar(title && title[0] ? title : T("Diagramm", "Chart", "Gráfico", "Graphique", "Grafico"));
    if (n > 7) n = 7;
    float maxv = 0;
    for (int i = 0; i < n; i++) if (values[i] > maxv) maxv = values[i];
    if (maxv <= 0) maxv = 1;
    int top = 50, bottom = 178, slot = 188 / (n ? n : 1);
    for (int i = 0; i < n; i++) {
        int h = (int)((bottom - top) * values[i] / maxv);
        int x = 6 + i * slot + slot / 6;
        int w = slot * 2 / 3;
        gfx_fill_rect(x, bottom - h, w, h, BLACK);
        char v[16];
        snprintf(v, sizeof(v), "%g", values[i]);
        int vw = gfx_text_width(&font_text, v);
        gfx_text(&font_text, x + (w - vw) / 2, bottom - h - font_text.height, v, BLACK);
        if (labels && labels[i]) {
            char lab[8];
            snprintf(lab, sizeof(lab), "%.4s", labels[i]);
            int lw = gfx_text_width(&font_text, lab);
            gfx_text(&font_text, x + (w - lw) / 2, bottom + 2, lab, BLACK);
        }
    }
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

static void qr_draw(esp_qrcode_handle_t qr, void *user)
{
    int size = esp_qrcode_get_size(qr);
    int scale = 150 / size;
    if (scale < 1) scale = 1;
    int ox = (200 - size * scale) / 2, oy = 30 + (150 - size * scale) / 2;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            if (esp_qrcode_get_module(qr, x, y)) gfx_fill_rect(ox + x * scale, oy + y * scale, scale, scale, BLACK);
}

void ui_show_qr(const char *title, const char *content)
{
    begin();
    title_bar(title && title[0] ? title : T("QR-Code", "QR code", "Código QR", "Code QR", "Codice QR"));
    esp_qrcode_config_t cfg = { .display_func_with_cb = qr_draw, .max_qrcode_version = 10,
                                .qrcode_ecc_level = ESP_QRCODE_ECC_LOW, .user_data = NULL };
    esp_qrcode_generate(&cfg, content);
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

static void cloud(int x, int y, int s, int c)
{
    gfx_fill_circle(x - s, y, s * 2 / 3, c);
    gfx_fill_circle(x, y - s / 2, s, c);
    gfx_fill_circle(x + s, y, s * 3 / 4, c);
    gfx_fill_rect(x - s, y, 2 * s, s * 3 / 4, c);
}

static void weather_icon(wx_icon_t ic, int x, int y, int s)
{
    switch (ic) {
        case ICON_SONNE:
            gfx_fill_circle(x, y, s * 2 / 3, BLACK);
            for (int a = 0; a < 360; a += 45) {
                float r = a * (float)M_PI / 180.0f;
                gfx_thick_line(x + (int)(cosf(r) * s * 0.9f), y + (int)(sinf(r) * s * 0.9f),
                               x + (int)(cosf(r) * s * 1.3f), y + (int)(sinf(r) * s * 1.3f), 3, BLACK);
            }
            break;
        case ICON_TEILWEISE:
            gfx_fill_circle(x - s / 3, y - s / 3, s / 2, BLACK);
            cloud(x + s / 4, y + s / 4, s * 2 / 3, WHITE);
            cloud(x + s / 4, y + s / 4, s / 2, BLACK);
            break;
        case ICON_NEBEL:
            for (int i = 0; i < 4; i++) gfx_thick_line(x - s, y - s / 2 + i * s / 3, x + s, y - s / 2 + i * s / 3, 3, BLACK);
            break;
        case ICON_WOLKEN:
            cloud(x, y, s * 2 / 3, BLACK);
            break;
        case ICON_REGEN:
        case ICON_SCHNEE:
        case ICON_GEWITTER:
            cloud(x, y - s / 3, s * 2 / 3, BLACK);
            for (int i = -1; i <= 1; i++) {
                int px = x + i * s / 2, py = y + s / 2;
                if (ic == ICON_REGEN) gfx_thick_line(px, py, px - s / 6, py + s / 3, 2, BLACK);
                else if (ic == ICON_SCHNEE) { gfx_text(&font_title, px - 5, py - 6, "*", BLACK); }
            }
            if (ic == ICON_GEWITTER) {
                gfx_thick_line(x, y + s / 3, x - s / 5, y + s * 2 / 3, 3, BLACK);
                gfx_thick_line(x - s / 5, y + s * 2 / 3, x + s / 6, y + s * 2 / 3, 3, BLACK);
                gfx_thick_line(x + s / 6, y + s * 2 / 3, x - s / 8, y + s, 3, BLACK);
            }
            break;
    }
}

void ui_show_weather(const wx_t *w)
{
    begin();
    title_bar(w->ort);
    weather_icon(w->icon, 50, 66, 28);
    char buf[32];
    snprintf(buf, sizeof(buf), "%.0f°", w->temp);
    gfx_text(&font_big, 104, 36, buf, BLACK);
    gfx_text_aligned(&font_text, 102, w->beschreibung, ALIGN_CENTER, BLACK);
    gfx_hline(6, 124, 188, BLACK);
    int col = 188 / (w->n_days ? w->n_days : 1);
    for (int i = 0; i < w->n_days; i++) {
        int x = 6 + i * col, cx = x + col / 2;
        int tw = gfx_text_width(&font_text, w->days[i].tag);
        gfx_text(&font_text, cx - tw / 2, 127, w->days[i].tag, BLACK);
        weather_icon(w->days[i].icon, cx, 158, 12);
        snprintf(buf, sizeof(buf), "%.0f/%.0f°", w->days[i].tmin, w->days[i].tmax);
        tw = gfx_text_width(&font_text, buf);
        gfx_text(&font_text, cx - tw / 2, 182, buf, BLACK);
    }
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}

void ui_show_timer(const char *name, int remaining_s, int total_s)
{
    begin();
    title_bar(name && name[0] ? name : "Timer");
    char buf[16];
    if (remaining_s >= 3600) snprintf(buf, sizeof(buf), "%d:%02d:%02d", remaining_s / 3600, (remaining_s / 60) % 60, remaining_s % 60);
    else snprintf(buf, sizeof(buf), "%d:%02d", remaining_s / 60, remaining_s % 60);
    gfx_text_aligned(&font_big, 64, buf, ALIGN_CENTER, BLACK);
    gfx_rect(14, 140, 172, 16, BLACK);
    if (total_s > 0) {
        int w = 168 * (total_s - remaining_s) / total_s;
        gfx_fill_rect(16, 142, w, 12, BLACK);
    }
    footer_usage(183);
    s_widget = true;
    end();
}

void ui_show_alarm(const char *title, const char *text)
{
    begin();
    gfx_fill_rect(0, 0, 200, 30, BLACK);
    gfx_text_aligned(&font_title, 4, title, ALIGN_CENTER, WHITE);
    // Glocke
    gfx_fill_circle(100, 78, 26, BLACK);
    gfx_fill_rect(74, 78, 53, 26, BLACK);
    gfx_fill_rect(66, 102, 69, 6, BLACK);
    gfx_fill_circle(100, 114, 6, BLACK);
    gfx_text_box(&font_text, 4, 132, 192, 66, text, ALIGN_CENTER, true, BLACK);
    s_widget = true;
    end();
}

bool ui_player_visible(void) { return s_player_on; }

void ui_show_player(const char *title, const char *track, int n, int total, int secs, int permille, bool paused)
{
    bool was_on = s_player_on;
    s_widget = false;
    begin();
    if (!was_on) s_pending_full = true;
    s_player_on = true;
    // Zeichen: Dreieck beim Abspielen, zwei Balken in der Pause
    if (paused) {
        gfx_fill_rect(88, 8, 9, 30, BLACK);
        gfx_fill_rect(104, 8, 9, 30, BLACK);
    } else {
        for (int i = 0; i < 28; i++) gfx_vline(88 + i, 8 + i * 15 / 28, 31 - 2 * (i * 15 / 28), BLACK);
    }
    draw_battery(198, 3);
    // Titel gross, wenn er in zwei Zeilen passt, sonst kleiner
    const font_t *f = &font_title;
    if (gfx_text_box(f, 4, 0, 192, 200, title, ALIGN_CENTER, false, BLACK) > 2 * f->height) f = &font_text;
    int room = track[0] ? 52 : 86;
    int h = gfx_text_box(f, 4, 0, 192, room, title, ALIGN_CENTER, false, BLACK);
    gfx_text_box(f, 4, 48 + (room - h) / 2, 192, room, title, ALIGN_CENTER, true, BLACK);
    if (track[0]) gfx_text_box(&font_small, 4, 104, 192, 2 * font_small.height, track, ALIGN_CENTER, true, BLACK);
    gfx_rect(14, 138, 172, 12, BLACK);
    gfx_fill_rect(16, 140, 168 * (permille < 0 ? 0 : permille > 1000 ? 1000 : permille) / 1000, 8, BLACK);
    char buf[64];
    int min = secs / 60;
    if (total > 1) snprintf(buf, sizeof(buf), T("%d von %d · %d Min.", "%d of %d · %d min", "%d de %d · %d min", "%d sur %d · %d min", "%d di %d · %d min"), n, total, min);
    else snprintf(buf, sizeof(buf), T("%d Min.", "%d min", "%d min", "%d min", "%d min"), min);
    gfx_text_aligned(&font_text, 153, buf, ALIGN_CENTER, BLACK);
    gfx_hline(6, 178, 188, BLACK);
    gfx_text_aligned(&font_small, 182, paused ? T("Knopf kurz: weiter, lang: Ende", "Button short: play, long: stop", "Botón corto: seguir, largo: fin", "Bouton court : lire, long : fin", "Tasto breve: riparti, lungo: fine")
        : T("Knopf kurz: Pause, lang: Ende", "Button short: pause, long: stop", "Botón corto: pausa, largo: fin", "Bouton court : pause, long : fin", "Tasto breve: pausa, lungo: fine"), ALIGN_CENTER, BLACK);
    end();
}

void ui_upload(void)
{
    s_widget = false;
    begin();
    title_bar("MP3");
    draw_face(FACE_LISTENING, 100, 88, 62);
    gfx_text_box(&font_text, 4, 140, 192, 58, T("Ich bekomme neue MP3s. Bitte nicht ausschalten.", "I’m getting new MP3s. Please don’t switch me off.", "Estoy recibiendo MP3 nuevos. No me apagues, por favor.", "Je reçois de nouveaux MP3. Ne m’éteins pas, s’il te plaît.", "Sto ricevendo nuovi MP3. Non spegnermi, per favore."), ALIGN_CENTER, true, BLACK);
    end();
}

void ui_show_status(const char *version, const status_row_t *r, int n)
{
    begin();
    // Logo in halber Groesse, daneben Name und Version
    for (int y = 0; y < LOGO_H / 2; y++)
        for (int x = 0; x < LOGO_W / 2; x++) {
            int on = 0, row = (LOGO_W + 7) / 8;
            for (int k = 0; k < 4; k++) {
                int px = 2 * x + (k & 1), py = 2 * y + (k >> 1);
                on += (logo_bits[py * row + px / 8] >> (7 - px % 8)) & 1;
            }
            if (on >= 2) gfx_pixel(x, y, BLACK);
        }
    char buf[64];
    gfx_text(&font_title, 199 - gfx_text_width(&font_title, "Schlaumeier"), 8, "Schlaumeier", BLACK);
    snprintf(buf, sizeof(buf), "Version %s", version);
    gfx_text(&font_text, 199 - gfx_text_width(&font_title, "Schlaumeier"), 30, buf, BLACK);
    gfx_hline(6, 53, 188, BLACK);
    int left = 0, step = n > 8 ? 15 : 17;
    for (int i = 0; i < n; i++) {
        int w = gfx_text_width(&font_small, r[i].name);
        if (w > left) left = w;
    }
    for (int i = 0, y = 57; i < n && y + 14 <= 200; i++, y += step) {
        gfx_text(&font_small, 6, y, r[i].name, BLACK);
        fit_text(&font_small, r[i].value, 196 - (left + 12), buf, sizeof(buf));
        gfx_text(&font_small, left + 12, y, buf, BLACK);
    }
    s_widget = true;
    end();
}

void ui_show_usage(void)
{
    begin();
    title_bar(T("Verbrauch", "Usage", "Consumo", "Consommation", "Consumi"));
    const usage_t *u = usage_get();
    char a[16], b[16], line[64];
    fmt_dollar(a, sizeof(a), u->cost_today);
    snprintf(line, sizeof(line), T("Heute: %d Fragen", "Today: %d questions", "Hoy: %d preguntas", "Aujourd’hui : %d questions", "Oggi: %d domande"), u->questions_today);
    gfx_text(gfx_text_width(&font_text, line) <= 188 ? &font_text : &font_small, 8, 36, line, BLACK);
    snprintf(line, sizeof(line), T("Kosten heute: %s", "Cost today: %s", "Coste hoy: %s", "Coût du jour : %s", "Costo oggi: %s"), a);
    gfx_text(&font_text, 8, 54, line, BLACK);
    fmt_dollar(a, sizeof(a), u->cost_month);
    fmt_dollar(b, sizeof(b), g_cfg.budget_monat);
    snprintf(line, sizeof(line), T("Monat (%dk Tokens)", "Month (%dk tokens)", "Mes (%dk tokens)", "Mois (%dk jetons)", "Mese (%dk token)"), u->tokens_month / 1000);
    gfx_text(&font_text, 8, 82, line, BLACK);
    gfx_text_aligned(&font_big, 104, a, ALIGN_CENTER, BLACK);
    gfx_rect(8, 156, 184, 16, BLACK);
    float frac = g_cfg.budget_monat > 0 ? u->cost_month / g_cfg.budget_monat : 0;
    if (frac > 1) frac = 1;
    gfx_fill_rect(10, 158, (int)(180 * frac), 12, BLACK);
    snprintf(line, sizeof(line), T("von %s Budget", "of %s budget", "de %s de presupuesto", "sur %s de budget", "su %s di budget"), b);
    gfx_text_aligned(&font_text, 178, line, ALIGN_CENTER, BLACK);
    s_widget = true;
    remember(REPLAY_FRAME, false);
    end();
}
