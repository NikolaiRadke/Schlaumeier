// Kosten und Fragen zaehlen. Preise in US-Dollar pro 1 Mio. Tokens,
// Stand Dezember 2026 laut OpenAI-Preisseite.
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "nvs.h"
#include "config.h"
#include "usage.h"

static const char *TAG = "usage";
static usage_t s_u;

typedef struct { float audio_in, audio_cached, audio_out, text_in, text_cached, text_out; } price_t;
static const price_t PRICE_MINI = { 10.0f, 0.30f, 20.0f, 0.60f, 0.06f, 2.40f };  // gpt-realtime-2.1-mini
static const price_t PRICE_FULL = { 32.0f, 0.40f, 64.0f, 4.00f, 0.40f, 24.0f };  // gpt-realtime-2.1

static void today(int *day, int *month)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    *day = (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday;
    *month = *day / 100;
}

static void roll_over(void)
{
    int d, m;
    today(&d, &m);
    if (d < 20250101) return;  // Uhrzeit noch nicht gestellt
    if (s_u.month != m) { s_u.month = m; s_u.cost_month = 0; s_u.tokens_month = 0; }
    if (s_u.day != d) { s_u.day = d; s_u.questions_today = 0; s_u.cost_today = 0; }
}

void usage_init(void)
{
    memset(&s_u, 0, sizeof(s_u));
    nvs_handle_t h;
    if (nvs_open("usage", NVS_READONLY, &h) == ESP_OK) {
        size_t n = sizeof(s_u);
        nvs_get_blob(h, "u", &s_u, &n);
        nvs_close(h);
    }
    roll_over();
}

void usage_save(void)
{
    nvs_handle_t h;
    if (nvs_open("usage", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "u", &s_u, sizeof(s_u));
        nvs_commit(h);
        nvs_close(h);
    }
}

const usage_t *usage_get(void)
{
    roll_over();
    return &s_u;
}

static int geti(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valueint : 0;
}

void usage_add_response(const cJSON *u)
{
    if (!u) return;
    roll_over();
    const price_t *p = strstr(g_cfg.modell, "mini") ? &PRICE_MINI : &PRICE_FULL;
    const cJSON *in = cJSON_GetObjectItemCaseSensitive(u, "input_token_details");
    const cJSON *out = cJSON_GetObjectItemCaseSensitive(u, "output_token_details");
    const cJSON *cached = in ? cJSON_GetObjectItemCaseSensitive(in, "cached_tokens_details") : NULL;
    int a_in = geti(in, "audio_tokens"), t_in = geti(in, "text_tokens");
    int a_c = geti(cached, "audio_tokens"), t_c = geti(cached, "text_tokens");
    int a_out = geti(out, "audio_tokens"), t_out = geti(out, "text_tokens");
    float cost = ((a_in - a_c) * p->audio_in + a_c * p->audio_cached + a_out * p->audio_out +
                  (t_in - t_c) * p->text_in + t_c * p->text_cached + t_out * p->text_out) / 1e6f;
    s_u.cost_today += cost;
    s_u.cost_month += cost;
    s_u.last_cost += cost;
    s_u.tokens_month += geti(u, "total_tokens");
    ESP_LOGI(TAG, "Antwort: %.4f $ (Audio %d/%d, Text %d/%d)", cost, a_in, a_out, t_in, t_out);
}

void usage_add_cost(float usd)
{
    roll_over();
    s_u.cost_today += usd;
    s_u.cost_month += usd;
    s_u.last_cost += usd;
}

void usage_add_tokens(int tokens)
{
    roll_over();
    s_u.tokens_month += tokens;
}

void usage_session_begin(void) { s_u.last_cost = 0; }

void usage_count_question(void)
{
    roll_over();
    s_u.questions_today++;
    usage_save();
}

int usage_questions_left(void)
{
    roll_over();
    int left = g_cfg.tageslimit - s_u.questions_today;
    return left < 0 ? 0 : left;
}

bool usage_limit_reached(void) { return usage_questions_left() <= 0; }
