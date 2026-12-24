#pragma once
// Welche KI-Modelle der Schlaumeier benutzt, samt Preisen fuer die Kostenanzeige.
// Die Liste modelle.json ist in der Firmware eingebaut und wird einmal am Tag aus dem
// GitHub-Repo geholt. Ersetzt ein Anbieter ein Modell, reicht dort eine geaenderte
// Zeile; geflasht werden muss nichts. Format: doku/Modelle.md
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

typedef enum {
    MODEL_OPENAI_VOICE, MODEL_OPENAI_STT, MODEL_OPENAI_SEARCH,
    MODEL_GEMINI_VOICE,
    MODEL_MISTRAL_CHAT, MODEL_MISTRAL_STT, MODEL_MISTRAL_TTS,
    MODEL_N
} model_role_t;

#define MODEL_NAME_LEN 48

typedef struct {
    float audio_in, audio_cached, audio_out;   // US-Dollar je 1 Mio. Tokens
    float text_in, text_cached, text_out;
    float per_search, per_minute, per_mchar;   // je Websuche, je Minute Ton, je 1 Mio. Zeichen
} model_price_t;

void models_init(void);                       // eingebaute Liste, dann die zuletzt geladene
void models_tick(time_t now, bool session);   // jede Sekunde: bei Bedarf neu laden
void models_pause(void);                      // vor einem Gespraech: laufendes Laden abbrechen
bool models_busy(void);
void models_refresh(void);                    // Liste bald neu laden

// Name des Modells: die Einstellung des Nutzers, sonst die Liste
void model_name(model_role_t role, char out[MODEL_NAME_LEN]);
void model_name_auto(model_role_t role, char out[MODEL_NAME_LEN]);   // nur die Liste
model_price_t model_price(model_role_t role);
// Alter Vorgabewert, der als feste Einstellung gespeichert wurde? Zaehlt als "automatisch".
bool model_is_old_default(const char *name);
// Der Anbieter kennt das Modell nicht (mehr): Meldung fuers Display schreiben und die Liste neu laden
void model_gone(char *out, size_t len);
// Meldet der Anbieter mit diesem Fehler, dass es das Modell nicht gibt?
bool model_error(int status, const char *text);
