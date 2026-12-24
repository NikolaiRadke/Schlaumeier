#pragma once
#include <stdbool.h>

// Passwort fuer die Einrichtungsseite (freiwillig). Gespeichert ist nur ein
// gesalzener Hash im NVS. Es haelt neugierige Finger von der Seite fern, schuetzt
// aber nicht vor dem Auslesen des Flash-Speichers.
#define LOCK_PW_MIN 4
#define LOCK_PW_MAX 64   // Bytes

void lock_init(void);
bool lock_is_set(void);
bool lock_is_open(void);              // kein Passwort gesetzt oder richtig eingegeben
void lock_close(void);                // neue Verbindung: Passwort wieder noetig
int lock_wait_s(void);                // so lange ist nach Fehlversuchen Pause, 0 = keine
bool lock_try(const char *pw);        // zaehlt Fehlversuche; in der Pause immer false
bool lock_set(const char *pw);        // "" entfernt das Passwort
