#pragma once
// Dateien aus dem GitHub-Repo holen: Modell-Liste, Anbieter-Datei und neue Firmware
#include <stdbool.h>
#include <stddef.h>

#ifndef REPO_BASE
#define REPO_BASE  "https://raw.githubusercontent.com/NikolaiRadke/Schlaumeier/main/"
#endif
#define REPO_AGENT "Schlaumeier/1.0"

// Textdatei laden (PSRAM, mit free() freigeben). NULL: nicht erreichbar, zu gross oder abgebrochen
char *repo_get(const char *file, size_t max, const volatile bool *abort);
// Versionen wie "0.9.8" vergleichen: < 0, 0 oder > 0
int version_cmp(const char *a, const char *b);
