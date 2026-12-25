#pragma once
#include <stdbool.h>

// Einstellungen aus schlaumeier.txt im Flash-Speicher (Format: SCHLUESSEL=Wert)
typedef struct {
    char wlan_ssid[33];
    char wlan_pass[65];
    char sprache[4];       // "de" (Standard), "en", "es", "fr", "it"
    char anbieter[8];      // "openai" (Standard), "gemini", "mistral" oder "eigen" (own.h)
    char openai_key[200];
    char gemini_key[120];
    char mistral_key[120];
    char gemini_modell[48];   // leer = automatisch (models.h)
    char gemini_stimme[24];   // Standard: Kore
    char mistral_modell[48];  // leer = automatisch
    char mistral_stimme[24];  // Standard: voice_481 (Heidi, deutsch)
    char modell[48];       // leer = automatisch
    char stimme[16];       // Standard: marin
    char ort_name[48];     // fuer das Wetter, z. B. "Hannover"
    float ort_lat;
    float ort_lon;
    char zeitzone[48];     // POSIX-TZ, Standard: Europa/Berlin
    int tageslimit;        // Fragen pro Tag, Standard 10
    float budget_monat;    // US-Dollar pro Monat fuer den Balken, Standard 3
    int lautstaerke;       // 0..100, Standard 70
    int mikro_db;          // Mikrofonverstaerkung in dB, Standard 36
    int ruhe_bis_stunde;   // Standard 7 (fuer "sei still bis morgen frueh")
    char persoenlichkeit[400];
    char suche[8];         // "an", "zuruf" (nur auf ausdrueckliche Bitte) oder "aus"
    char suchmodell[48];   // Modell fuer die Websuche, leer = automatisch
    bool rueckfrage;       // nach der Antwort ohne Wake Word weiterreden, Standard: an
    int bilderrahmen;      // Minuten: so lange stehen Uhr und eigene Bilder abwechselnd, 0 = aus, Standard 5
    char haltestellen[200]; // Heimat-Haltestellen fuer Abfahrten, mit ; getrennt (hoechstens 3)
    char heim_adresse[96];  // Start fuer die Verbindungssuche, nur Anzeige; gesucht wird mit den Koordinaten
    float heim_lat, heim_lon;   // beide 0 = nicht gesetzt
    bool kinder;           // Kindersicherung, Standard: aus
    bool kinder_suche;     // Websuche trotz Kindersicherung, Standard: aus
    bool kinder_bilder;    // Wikipedia-Fotos trotz Kindersicherung, Standard: aus
    char wakeword[16];     // "eigenes" (falls hochgeladen, sonst "Schlaumeier" auf Deutsch, "Hi ESP" in anderen Sprachen), "schlaumeier", "hallo_esp", "hi_esp"
    int empfindlichkeit;   // Wake Word: -4 (braucht es deutlich) bis 4 (hoert leichter), Standard 0
    char personen[200];    // eigene Todo-Listen, mit Komma getrennt (todo.h)
} config_t;

extern config_t g_cfg;

// Was wirklich gilt, die Kindersicherung eingerechnet
const char *config_search_mode(void);   // "an", "zuruf" oder "aus"
bool config_photos_allowed(void);       // Wikipedia-Fotos

// Kalender (ICS-Adressen), im PSRAM. Schluessel KALENDER1_NAME, KALENDER1_URL ... KALENDER5_URL
#define CAL_N 5
typedef struct {
    char name[CAL_N][32];
    char url[CAL_N][400];    // geheim: nie ins Log, nie zuruecklesen
    int version;             // zaehlt bei jeder Aenderung hoch (Kalender neu laden)
} cal_cfg_t;
extern cal_cfg_t g_cal;

// Liest die Datei; fehlende Werte bekommen Standardwerte.
// Gibt false zurueck, wenn WLAN oder API-Key fehlen.
bool config_load(void);
// Aendert eine Einstellung sofort und dauerhaft in schlaumeier.txt
bool config_set(const char *key, const char *val);
// Mehrere auf einmal (legt die Datei an, falls sie fehlt). Rueckgabe wie config_set.
bool config_set_many(const char *const *keys, const char *const *vals, int n);
const char *config_last_error(void);      // Grund, wenn config_set/_many false liefert
// Anbieter
typedef enum { PROV_OPENAI, PROV_GEMINI, PROV_MISTRAL, PROV_OWN } provider_t;
provider_t config_provider(void);
const char *config_provider_name(void);   // "OpenAI", "Gemini", "Mistral", "Eigener"
const char *config_active_key(void);      // Key des gewaehlten Anbieters, beim eigenen dessen Adresse (ein Key ist dort freiwillig)
