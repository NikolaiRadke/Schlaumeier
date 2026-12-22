#pragma once
#include <stdbool.h>

// Websuche ueber die OpenAI Responses-API (Werkzeug web_search), mit demselben
// API-Key. Liefert eine kurze deutsche Antwort und die erste Quelle.
// Gibt false zurueck, wenn die Suche scheiterte; dann steht in answer der Grund.
bool search_web(const char *query, char *answer, int answer_len, char *source, int source_len);
