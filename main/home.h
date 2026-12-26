#pragma once
// Smart Home ueber Home Assistant im Heimnetz (HA_URL, HA_TOKEN). Der Schlaumeier schickt nur
// den Satz, Home Assistant versteht und schaltet selbst. Beschreibung: doku/Smart-Home.md
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

typedef struct {
    char url[120];
    char token[300];      // geheim: nie ins Log, nie zuruecklesen
} home_cfg_t;
extern home_cfg_t g_home;

void home_defaults(void);
bool home_apply(const char *key, const char *val);      // false = kein Schluessel dieses Teils
int home_dump(char *out, size_t len);                   // Zeilen fuer schlaumeier.txt

bool home_ready(void);                                  // Adresse und Token eingetragen?
cJSON *home_tool(void);                                 // Werkzeug "zuhause", NULL = nicht eingerichtet
char *home_run(const char *sentence);                   // Ergebnis fuers Modell (free())
// Fragt jemand nach dem Radio oder der Musik in einem Raum (heard), obwohl das Modell lautstaerke oder
// abspielen (title = Titel) gerufen hat? Dann der Hinweis fuers Modell (free()), sonst NULL
char *home_instead(const char *heard, const char *title);
// Verbindung pruefen (Einrichtungsseite). true: out = "<Version>|<Geraet>, <Geraet>",
// false: out = "adresse", "netz", "token" oder "http <Status>"
bool home_test(char *out, size_t len);
