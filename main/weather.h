#pragma once
#include <stdbool.h>
#include "ui.h"

// Holt Wetter von Open-Meteo (kostenlos, ohne Key). Schreibt eine kurze
// Textzusammenfassung fuer das Sprachmodell nach 'summary'.
bool weather_fetch(wx_t *out, char *summary, int summary_len);
// Ortsname -> Koordinaten (Open-Meteo Geocoding). found = gefundener Name.
bool weather_geocode(const char *name, float *lat, float *lon, char *found, int found_len);
