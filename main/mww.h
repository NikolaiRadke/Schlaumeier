#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Eigenes Wake Word mit microWakeWord (TFLite Micro).
// Laedt das Modell (.tflite) und seine Beschreibung (.json, ESPHome-Format)
// aus dem Flash-Speicher. false, wenn etwas fehlt oder nicht passt.
bool mww_load(const char *tflite_path, const char *json_path);
// 16-kHz-Audio hineinschieben. true, wenn das Wake Word erkannt wurde.
bool mww_feed(const int16_t *samples, size_t n);
// Nach einer Erkennung oder einem Gespraech: Verlauf vergessen
void mww_reset(void);
const char *mww_name(void);   // z. B. "Schlaumeier"

#ifdef __cplusplus
}
#endif
