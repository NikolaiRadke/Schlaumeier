#pragma once
// Schnittstellen der KI-Anbieter: Adressen und kleine Anpassungen der Nachrichten.
// anbieter.json ist in der Firmware eingebaut und wird wie modelle.json einmal am Tag aus dem
// GitHub-Repo geholt. Benennt ein Anbieter ein Feld um, reicht dort eine geaenderte Zeile.
// Die Server stehen fest im Code, damit keine Datei die Keys woanders hinschicken kann.
// Format: doku/Anbieter.md
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

typedef enum {
    API_OPENAI_VOICE, API_OPENAI_SEARCH,
    API_GEMINI_VOICE,
    API_MISTRAL_CHAT, API_MISTRAL_STT, API_MISTRAL_TTS, API_MISTRAL_SEARCH,
    API_N
} api_t;

void api_init(void);                               // eingebaute Datei
bool api_use(const char *txt, const char *from);   // geladene Datei pruefen und uebernehmen; false = unbrauchbar

void api_url(api_t a, const char *model, char *out, size_t len);
void api_out(api_t a, cJSON *msg);                 // Startnachricht oder Anfrage anpassen
void api_event_out(api_t a, cJSON *msg);           // andere gesendete Nachricht: nur der Ereignisname
void api_in(api_t a, cJSON *msg);                  // empfangene Nachricht auf die bekannten Namen bringen
// Tonstueck: was vor und hinter den Base64-Daten steht
#define API_HEAD_LEN 200
#define API_TAIL_LEN 40
void api_audio(api_t a, char head[API_HEAD_LEN], char tail[API_TAIL_LEN]);
