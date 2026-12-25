#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    RT_CONNECTING,    // Verbindung wird aufgebaut
    RT_LISTENING,     // hoert zu
    RT_THINKING,      // Frage ist da, Antwort kommt
    RT_SPEAKING,      // spricht
    RT_FOLLOWUP,      // wartet auf eine Rueckfrage
    RT_ENDED,         // Sitzung vorbei
    RT_FAILED,        // Fehler
} rt_state_t;

typedef void (*rt_state_cb_t)(rt_state_t s, const char *info);

void rt_init(rt_state_cb_t cb);
bool rt_start(void);         // nach dem Wake Word
// Ein Skill meldet sich von selbst: gleich mit ihm anfangen, ohne auf eine Frage zu warten
bool rt_start_skill(const char *id, const char *name);
void rt_warm(void);          // eigener Anbieter im Heimnetz: Modell schon einmal laden lassen
void rt_stop(void);          // Sitzung beenden
// true, wenn die letzte Sitzung per Taste oder Verabschiedung beendet wurde
bool rt_user_ended(void);
bool rt_active(void);
// Mikrofon (16 kHz mono, aufbereitet) - aus der Audio-Task
void rt_push_audio(const int16_t *pcm, int samples);
const char *rt_last_answer(void);
bool rt_widget_this_turn(void);
// Abschrift pruefen: 0 = Frage, 1 = ignorieren (Geraeusch, Fuellwort), 2 = Verabschiedung
int rt_judge_transcript(const char *t);
