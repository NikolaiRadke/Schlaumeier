#pragma once
// Wochenplan eines Skills aus der Kopfzeile "Zeit:", zum Beispiel "Mo-Fr 07:00, Sa 9:30"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define PLAN_SLOTS 6
typedef struct { uint8_t days; uint16_t min; } plan_slot_t;    // Bit 0 = Sonntag, Minute des Tages
typedef struct { int n; plan_slot_t slot[PLAN_SLOTS]; } plan_t;

// Deutsch und Englisch: Mo, Montag, Mon, Mo-Fr, täglich, werktags, Wochenende, daily, weekdays, weekend.
// Uhrzeiten in 24 Stunden: 7:00, 07.00 oder 7 Uhr. Ohne Tag gilt sie täglich. false = nicht verstanden
bool plan_parse(const char *txt, plan_t *p);
// Beginnt zwischen from (nicht mehr) und to (noch) eine Minute aus dem Plan? Schaut höchstens 10 Minuten zurück
bool plan_due(const plan_t *p, time_t from, time_t to);
