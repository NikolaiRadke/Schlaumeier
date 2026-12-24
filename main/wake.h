#pragma once
#include <stdint.h>
#include <stdbool.h>

// Wird aus der Audio-Task gerufen: Wake Word erkannt
typedef void (*wake_cb_t)(void);
// Aufbereitetes Mikrofonsignal (16 kHz mono), solange das Streaming laeuft
typedef void (*stream_cb_t)(const int16_t *pcm, int samples);

bool wake_init(wake_cb_t on_wake, stream_cb_t on_audio);
void wake_set_listening(bool on);   // Wake Word an/aus (z. B. Ruhemodus)
void wake_set_streaming(bool on);   // Mikrofon an die Sitzung weiterreichen
// Mikrofon und Erkennung ganz anhalten (MP3s, Hochladen). Kehrt zurueck, wenn niemand mehr
// vom Codec liest; danach darf die Abtastrate wechseln.
void wake_pause(bool on);
bool wake_ready(void);             // wake_init ist durch, das Geraet laeuft
const char *wake_word_name(void);  // "Schlaumeier", "Hallo ESP", "Hi ESP" oder das eigene Wort
