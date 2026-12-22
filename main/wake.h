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
const char *wake_word_name(void);  // "Hallo ESP", "Hi ESP" oder das eigene Wort
