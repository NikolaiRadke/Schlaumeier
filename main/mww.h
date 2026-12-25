#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Wake Word mit einem microWakeWord-Modell (TFLite Micro). Eins von beiden laden,
// false heisst: fehlt oder passt nicht.
bool mww_load_builtin(void);   // "Schlaumeier", steckt in der Firmware (main/wakeword/)
bool mww_load(const char *tflite_path, const char *json_path);   // eigenes Modell samt Beschreibung

// 16-kHz-Ton hineinschieben. true, wenn das Wake Word erkannt wurde.
bool mww_feed(const int16_t *samples, size_t n);
// Nach einer Pause oder einem Gespraech: Verlauf vergessen
void mww_reset(void);
// Empfindlichkeit: 0 = Schwelle aus der Beschreibung, bis -4 strenger, bis 4 lockerer
void mww_set_sensitivity(int level);
float mww_threshold(float base, int level);   // dieselbe Rechnung fuer WakeNet
const char *mww_name(void);   // z. B. "Schlaumeier"

#ifdef __cplusplus
}
#endif
