#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

#if CONFIG_SCHLAUMEIER_EIGENES_WAKEWORD
// Eigenes Wake Word mit microWakeWord (TFLite Micro).
// Laedt das Modell (.tflite) und seine Beschreibung (.json, ESPHome-Format)
// aus dem Flash-Speicher. false, wenn etwas fehlt oder nicht passt.
bool mww_load(const char *tflite_path, const char *json_path);
// 16-kHz-Audio hineinschieben. true, wenn das Wake Word erkannt wurde.
bool mww_feed(const int16_t *samples, size_t n);
// Nach einer Erkennung oder einem Gespraech: Verlauf vergessen
void mww_reset(void);
const char *mww_name(void);   // z. B. "Schlaumeier"
#else
// Fertige Firmware ohne microWakeWord: es gelten immer die eingebauten Woerter
static inline bool mww_load(const char *t, const char *j) { return false; }
static inline bool mww_feed(const int16_t *s, size_t n) { return false; }
static inline void mww_reset(void) {}
static inline const char *mww_name(void) { return ""; }
#endif

#ifdef __cplusplus
}
#endif
