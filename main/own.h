#pragma once
// Eigener KI-Anbieter (ANBIETER=eigen): Server mit der Schnittstelle von OpenAI, im Netz oder
// zu Hause (Ollama, Speaches, LocalAI ...). Jeder Schritt der Kette darf seinen eigenen haben.
// Beschreibung: doku/Eigener-Anbieter.md
#include <stdbool.h>
#include <stddef.h>

typedef enum { OWN_CHAT, OWN_STT, OWN_TTS, OWN_N } own_step_t;

typedef struct {
    char url[OWN_N][120];     // STT leer = wie CHAT, TTS leer = wie STT; der Key folgt der Adresse
    char key[OWN_N][200];     // darf fehlen
    char model[OWN_N][80];
    char voice[64];
    float price;              // US-Dollar je Frage, nur fuer die Kostenanzeige
} own_cfg_t;
extern own_cfg_t g_own;

void own_defaults(void);
bool own_apply(const char *key, const char *val);       // false = kein Schluessel dieses Teils
int own_dump(char *out, size_t len);                    // Zeilen fuer schlaumeier.txt

// Ganze Adresse des Schritts. false = fehlt, unlesbar oder unverschluesselt ausserhalb des Heimnetzes
bool own_url(own_step_t s, char *out, size_t len);
bool own_local(own_step_t s);                           // steht der Server im Heimnetz?
const char *own_key(own_step_t s);
// Adresse eines anderen Dienstes nach denselben Regeln: "http://192.168.1.20:8123", ohne Schraegstrich am Ende.
// port = Vorgabe im Heimnetz ohne Verschluesselung, falls keiner dasteht
bool own_address(const char *u, const char *port, char *out, size_t len);
void own_host(own_step_t s, char *out, size_t len);     // "192.168.1.20:11434", fuer Meldungen
// Antwort zum Vorlesen aufraeumen: Denktext, Markdown und Emojis weg
void own_clean(char *txt);
