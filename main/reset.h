#pragma once

// Werksreset: loescht alles Persoenliche (Einstellungen, Keys, Passwort, Notizen,
// Listen, Skills, Bilder, eigenes Wake Word) und startet neu. Die Firmware bleibt.
#define RESET_HOLD_S 10        // so lange beide Tasten halten

void factory_reset(void);          // kehrt nicht zurueck
void factory_reset_resume(void);   // beim Start: einen unterbrochenen Reset zu Ende bringen
