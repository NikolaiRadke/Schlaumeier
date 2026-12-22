#pragma once
#include <stdbool.h>
#include "cJSON.h"

typedef struct {
    int day;              // JJJJMMTT
    int month;            // JJJJMM
    int questions_today;
    float cost_today;     // US-Dollar
    float cost_month;
    int tokens_month;     // alle Tokens im Monat
    float last_cost;      // letzte Sitzung
} usage_t;

void usage_init(void);
const usage_t *usage_get(void);
void usage_add_response(const cJSON *usage);  // "usage" aus response.done
void usage_add_cost(float usd);               // z. B. Websuche
void usage_add_tokens(int tokens);              // fuer die Monatssumme
void usage_count_question(void);
int usage_questions_left(void);
bool usage_limit_reached(void);
void usage_session_begin(void);
void usage_save(void);
