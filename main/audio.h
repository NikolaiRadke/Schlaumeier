#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "driver/i2c_master.h"

#define AUDIO_RATE 16000   // Codec-Takt fuer Mikrofon und Lautsprecher

bool audio_init(i2c_master_bus_handle_t bus);
// Liest Stereo-Frames: links Mikrofon, rechts Lautsprecher-Referenz (fuer AEC)
int audio_read(int16_t *frames, int n_frames);

// Abspielen (16 kHz mono). Daten landen in einem Puffer und laufen im Hintergrund ab.
void audio_play(const int16_t *pcm, int samples);
// 24-kHz-Audio von OpenAI: wird auf 16 kHz umgerechnet und abgespielt
void audio_play_24k(const int16_t *pcm, int samples);
void audio_play_reset_resampler(void);
void audio_stop(void);          // Puffer leeren
bool audio_is_playing(void);    // spielt gerade oder hat noch Daten
void audio_wait_done(int timeout_ms);
void audio_set_volume(int vol); // 0..100
// Musik (mp3.c): eigene Abtastrate, das Mikrofon muss dabei ruhen (wake_pause).
// Solange sie laeuft, sind Toene und audio_play() stumm.
void audio_music_begin(void);
bool audio_music_rate(int hz);  // spielt den Rest zu Ende und stellt um
void audio_music_write(const int16_t *pcm, int samples);   // mono
int audio_music_buffered(void); // Samples, die noch nicht gespielt sind
void audio_music_end(void);     // sofort still, zurueck auf 16 kHz
int audio_get_volume(void);

typedef enum { TONE_WAKE, TONE_DONE, TONE_ERROR, TONE_ALARM, TONE_LIMIT, TONE_CLICK, TONE_BYE, TONE_CLOSE } tone_t;
void audio_tone(tone_t t);

// 16 kHz mono -> 24 kHz mono fuer den Upload. Gibt die Anzahl Ausgabe-Samples zurueck.
int audio_resample_16_to_24(const int16_t *in, int n, int16_t *out, int out_max);
