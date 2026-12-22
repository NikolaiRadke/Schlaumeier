#pragma once
#include <stdbool.h>

// Akku am Messeingang GPIO 4 (ADC1 Kanal 3, Spannungsteiler 1:2)
void battery_init(void);
void battery_update(void);      // alle paar Sekunden aufrufen, glaettet die Messung
bool battery_present(void);     // false, wenn kein Akku eingebaut ist
int battery_mv(void);           // Akkuspannung in Millivolt
int battery_percent(void);      // 0..100
