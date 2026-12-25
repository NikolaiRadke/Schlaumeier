#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

// Die zwei Listen (Dateien im Speicher und Titel; Titel brauchen lang.h)
#define LIST_SHOP_FILE "liste.txt"
#define LIST_TODO_FILE "todo.txt"
#define LIST_SHOP_TXT T("Einkaufsliste", "Shopping list", "Compra", "Courses", "Spesa")
#define LIST_TODO_TXT T("Todo-Liste", "To-do list", "Pendientes", "À faire", "Da fare")

typedef enum { FACE_IDLE, FACE_LISTENING, FACE_THINKING, FACE_SPEAKING, FACE_SLEEPING, FACE_SAD } face_t;

typedef enum { ICON_SONNE, ICON_TEILWEISE, ICON_WOLKEN, ICON_NEBEL, ICON_REGEN, ICON_SCHNEE, ICON_GEWITTER } wx_icon_t;

typedef struct {
    char tag[12];
    wx_icon_t icon;
    float tmin, tmax;
    int regen;   // Regenwahrscheinlichkeit in %
} wx_day_t;

typedef struct {
    char ort[48];
    float temp;
    float wind;
    wx_icon_t icon;
    char beschreibung[40];
    int n_days;
    wx_day_t days[3];
} wx_t;

// Abfahrtstafel einer Haltestelle
#define DEP_ROWS 8
typedef struct {
    char line[10];      // Linie, z. B. "M4"
    char dest[48];      // Ziel
    char when[12];      // "3 min", "jetzt", "17:45"
    time_t t;           // Abfahrt (Unix-Zeit, mit Verspaetung), 0 = unbekannt
    char clock[6];      // Abfahrtszeit "17:45" (mit Verspaetung)
    int delay;          // Minuten Verspaetung, -1 = keine Echtzeitdaten
    bool cancelled;     // faellt aus
} dep_row_t;

typedef struct {
    char name[48];      // Haltestelle
    int n;
    dep_row_t r[DEP_ROWS];
} dep_board_t;

// Verbindung von Tuer zu Tuer
#define ROUTE_LEGS 8
#define ROUTE_TRIPS 3
typedef struct {
    char line[10];          // leer = zu Fuss
    char from[48], to[48];  // Haltestellen
    char dest[48];          // Richtung
    char track[8];          // Gleis, sonst leer
    time_t dep, arr;        // mit Verspaetung
    int delay;              // Minuten Verspaetung bei der Abfahrt, -1 = keine Echtzeitdaten
} route_leg_t;

typedef struct {
    time_t dep, arr;        // Aufbruch und Ankunft
    int n;                  // Teilstrecken; kurze Wege zwischen Bahnsteigen fehlen
    int transfers;
    route_leg_t leg[ROUTE_LEGS];
} route_trip_t;

typedef struct {
    char from[48], to[48];
    bool arrive;            // Ankunftszeit vorgegeben: spaeteste Abfahrt zuerst
    int n;
    route_trip_t trip[ROUTE_TRIPS];
} route_t;

void ui_init(void);
void ui_boot(const char *msg);
void ui_idle(void);
// Seiten hinter dem Startbildschirm: Termine der naechsten 7 Tage, Einkaufsliste, Todo-Liste.
// Leere fallen weg, lange gehen ueber mehrere Seiten. Durchgezaehlt ab 0.
typedef enum { SHEET_EVENTS, SHEET_SHOP, SHEET_TODO, SHEET_COUNT } ui_sheet_t;
bool ui_home_page(int idx);         // false: so viele Seiten gibt es nicht
int ui_home_index(void);            // gezeigte Seite, -1 = keine
bool ui_show_sheet(ui_sheet_t kind);   // auf Zuruf: erste Seite davon; false, wenn leer
bool ui_show_todo(int who);         // Aufgaben einer Person oder TODO_GROUPED = alle (todo.h)
bool ui_is_idle(void);     // zeigt gerade den Startbildschirm
void ui_sleep(void);
void ui_reset_countdown(int s);   // Werksreset: beide Tasten gehalten, noch s Sekunden
void ui_reset_running(void);      // Werksreset laeuft
void ui_low_battery(int pct);   // Warnung: Akku fast leer       // "Gute Nacht"-Bild vor dem Ausschalten
void ui_wait_shown(int timeout_ms);                        // Ruhebildschirm (Uhr, Liste, Verbrauch)
void ui_face(face_t f, const char *status);
void ui_answer(const char *text, bool follow_up);   // lange Antworten: kleiner oder in Seiten
void ui_tick(void);              // oft aufrufen: blaettert Antwortseiten weiter
int ui_answer_pages(void);       // Seitenzahl der gezeigten Antwort (0 = keine)
bool ui_answer_next_page(void);  // naechste Seite; false, wenn es keine Seiten gibt
void ui_error(const char *msg);
void ui_limit(void);
void ui_update_offer(const char *version);          // neue Firmware: Sprechknopf halten installiert sie
bool ui_update_visible(void);                       // diese Frage ist gerade zu sehen
void ui_update_running(const char *version, int percent);
void ui_update_done(const char *version);
void ui_quiet(int until_hour);

// Visualisierungen
void ui_show_text(const char *title, const char *text);
void ui_show_image(const char *title, const uint8_t *gray, int w, int h);   // Foto, Graustufen
void ui_show_picture(const uint8_t *frame, bool idle);   // fertiges Bild (EPD_BUF_SIZE); idle: Bilderrahmen
bool ui_frame_active(void);      // der Bilderrahmen zeigt gerade ein Bild
void ui_show_number(const char *title, const char *number, const char *unit, const char *text);
void ui_show_list(const char *title, const char **items, int n);
#define TABLE_ROWS 13          // samt Kopfzeile; was nicht mehr aufs Display passt, faellt unten weg
// Tabelle: je Zeile ein Text, Spalten mit | getrennt. head (oder NULL) ist die Kopfzeile.
// ">" am Anfang hebt eine Zeile hervor, "-" allein ist ein Trennstrich. Hat eine Zeile weniger
// Spalten als die Tabelle, reicht ihre erste ueber die freien und die letzte steht rechts.
void ui_show_table(const char *title, const char *head, const char **rows, int n);
void ui_show_bars(const char *title, const char **labels, const float *values, int n);
void ui_show_qr(const char *title, const char *content);
void ui_show_weather(const wx_t *w);
void ui_show_departures(const dep_board_t *b, int n);   // 1 bis 3 Haltestellen
void ui_show_route(const route_t *r);   // die erste Verbindung ausfuehrlich, die anderen als Zeiten
void ui_departures_tick(time_t now);   // jede Sekunde: Minuten der Abfahrtstafel herunterzaehlen
void dep_format_when(dep_row_t *r, time_t now);   // r->when aus r->t: "jetzt", "3 min", "17:45"

// Verlauf der letzten 10 Anzeigen (Antwort, Foto, Wetter, Abfahrten ...), [0] = neueste
typedef enum { REPLAY_NONE, REPLAY_FRAME, REPLAY_ANSWER, REPLAY_DEPARTURES } ui_replay_t;
void ui_set_departures_query(const char *stop, const char *line);   // vor ui_show_departures
int ui_history_count(void);
ui_replay_t ui_history_kind(int i);
void ui_history_query(int i, const char **stop, const char **line);   // Abfrage einer Abfahrtstafel
bool ui_history_show(int i);     // gemerktes Bild bzw. Antwort (mit Seiten) zeigen
void ui_history_freeze(bool on); // true: neue Anzeigen nicht in den Verlauf (beim Zurueckblaettern)
void ui_history_load(void);     // beim Start: Verlauf aus dem Speicher
void ui_history_flush(void);    // regelmaessig: neue Anzeigen speichern
bool ui_answer_last_page(void);  // Antwort steht auf der letzten Seite (oder hat keine Seiten)
void ui_show_timer(const char *name, int remaining_s, int total_s);
void ui_show_alarm(const char *title, const char *text);
void ui_show_usage(void);
#define STATUS_ROWS 10
typedef struct { const char *name, *value; } status_row_t;
void ui_show_status(const char *version, const status_row_t *r, int n);   // Kurzbefehl "Status"
// MP3-Spieler: Geschichte, Stueck n von total, Spielzeit und Fortschritt des Stuecks (Promille)
void ui_show_player(const char *title, const char *track, int n, int total, int secs, int permille, bool paused);
bool ui_player_visible(void);
void ui_upload(void);            // Einrichtungsseite schickt gerade MP3s

// true, solange eine Visualisierung aus dieser Antwort stehen bleiben soll
bool ui_widget_active(void);
void ui_widget_release(void);
