#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

// Ein Termin (ein Vorkommen; wiederkehrende Termine sind schon ausgerechnet)
typedef struct {
    int64_t start, end;     // Unix-Zeit; ganztaegig: lokale Mitternacht
    uint32_t uid;           // Hash der UID (fuer verschobene Einzeltermine)
    uint8_t cal;            // Nummer des Kalenders (0..4)
    uint8_t allday;
    uint8_t from_rule;      // aus einer Wiederholungsregel erzeugt
    char title[61];
} cal_event_t;

// Streaming-Leser fuer iCalendar (RFC 5545): Daten stueckweise hineingeben,
// er behaelt nur Vorkommen im Fenster [win_start, win_end).
// Zeiten ohne "Z" gelten als lokale Zeit (TZ muss gesetzt sein).
typedef struct ical ical_t;
ical_t *ical_new(int cal, time_t win_start, time_t win_end, cal_event_t *out, int max);
// Fuer Skills: der Ort kommt in Klammern hinter den Titel, abgesagte Termine bleiben mit
// diesem Wort davor erhalten (sonst fallen sie weg)
void ical_details(ical_t *p, const char *cancelled);
void ical_feed(ical_t *p, const char *data, size_t len);
int ical_finish(ical_t *p);     // gibt die Zahl der Termine zurueck und gibt p frei
