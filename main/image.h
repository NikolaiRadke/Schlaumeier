#pragma once
#include <stdbool.h>

// Sucht zu einem Begriff ein Foto in der deutschen Wikipedia und zeigt es an.
// title: gefundener Artikel; err: kurze Fehlermeldung fuer das Sprachmodell.
bool image_show_wikipedia(const char *query, char *title, int title_len, char *err, int err_len);
