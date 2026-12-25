#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "realtime.h"

// Kette fuer Mistral und den eigenen Anbieter (Spracherkennung -> Chat -> Sprachausgabe), gleiche Schnittstelle wie rt_*
void chain_init(rt_state_cb_t cb);
bool chain_start(const char *skill, const char *name);   // skill: gleich mit diesem Skill anfangen, sonst NULL
void chain_stop(void);
void chain_warm(void);
bool chain_active(void);
bool chain_user_ended(void);
const char *chain_last_answer(void);
bool chain_widget_this_turn(void);
void chain_push_audio(const int16_t *pcm, int samples);
