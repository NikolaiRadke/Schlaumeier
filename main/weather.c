#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "cJSON.h"
#include "config.h"
#include "weather.h"
#include "lang.h"

static const char *TAG = "wetter";

static void describe(int code, wx_icon_t *icon, const char **text)
{
    // WMO-Wettercodes
    if (code == 0) { *icon = ICON_SONNE; *text = T("klar", "clear", "despejado", "dégagé", "sereno"); }
    else if (code <= 2) { *icon = ICON_TEILWEISE; *text = code == 1 ? T("überwiegend klar", "mostly clear", "mayormente despejado", "plutôt dégagé", "quasi sereno") : T("teils bewölkt", "partly cloudy", "parcialmente nublado", "partiellement nuageux", "parzialmente nuvoloso"); }
    else if (code == 3) { *icon = ICON_WOLKEN; *text = T("bedeckt", "overcast", "cubierto", "couvert", "coperto"); }
    else if (code == 45 || code == 48) { *icon = ICON_NEBEL; *text = T("Nebel", "fog", "niebla", "brouillard", "nebbia"); }
    else if (code >= 51 && code <= 57) { *icon = ICON_REGEN; *text = T("Nieselregen", "drizzle", "llovizna", "bruine", "pioviggine"); }
    else if (code >= 61 && code <= 67) { *icon = ICON_REGEN; *text = T("Regen", "rain", "lluvia", "pluie", "pioggia"); }
    else if (code >= 71 && code <= 77) { *icon = ICON_SCHNEE; *text = T("Schnee", "snow", "nieve", "neige", "neve"); }
    else if (code >= 80 && code <= 82) { *icon = ICON_REGEN; *text = T("Regenschauer", "rain showers", "chubascos", "averses", "rovesci"); }
    else if (code == 85 || code == 86) { *icon = ICON_SCHNEE; *text = T("Schneeschauer", "snow showers", "chubascos de nieve", "averses de neige", "rovesci di neve"); }
    else if (code >= 95) { *icon = ICON_GEWITTER; *text = T("Gewitter", "thunderstorm", "tormenta", "orage", "temporale"); }
    else { *icon = ICON_WOLKEN; *text = T("wechselhaft", "changeable", "variable", "variable", "variabile"); }
}

static double num(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

static double arr(const cJSON *o, const char *k, int i)
{
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, k);
    const cJSON *v = cJSON_GetArrayItem(a, i);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

bool weather_fetch(wx_t *w, char *summary, int summary_len)
{
    char url[320];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code,wind_speed_10m"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
             "&timezone=auto&forecast_days=3",
             g_cfg.ort_lat, g_cfg.ort_lon);
    esp_http_client_config_t c = { .url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 8000 };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    bool ok = false;
    char *body = NULL;
    if (esp_http_client_open(h, 0) == ESP_OK) {
        esp_http_client_fetch_headers(h);
        int cap = 8192, len = 0;
        body = malloc(cap);
        int r;
        while (body && (r = esp_http_client_read(h, body + len, cap - 1 - len)) > 0) {
            len += r;
            if (len >= cap - 1) break;
        }
        if (body) body[len] = 0;
    }
    esp_http_client_cleanup(h);
    if (!body) return false;

    cJSON *j = cJSON_Parse(body);
    free(body);
    if (!j) return false;
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(j, "current");
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(j, "daily");
    if (cur && daily) {
        memset(w, 0, sizeof(*w));
        strncpy(w->ort, g_cfg.ort_name, sizeof(w->ort) - 1);
        w->temp = num(cur, "temperature_2m");
        w->wind = num(cur, "wind_speed_10m");
        const char *txt;
        describe((int)num(cur, "weather_code"), &w->icon, &txt);
        strncpy(w->beschreibung, txt, sizeof(w->beschreibung) - 1);
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        int n = snprintf(summary, summary_len, M("%s jetzt: %.0f Grad, %s, Wind %.0f km/h.", "%s now: %.0f degrees, %s, wind %.0f km/h."),
                         w->ort, w->temp, txt, w->wind);
        w->n_days = 3;
        for (int i = 0; i < 3; i++) {
            wx_day_t *d = &w->days[i];
            snprintf(d->tag, sizeof(d->tag), "%s", i == 0 ? T("Heute", "Today", "Hoy", "Auj.", "Oggi") : lang_weekday_short(t.tm_wday + i));
            describe((int)arr(daily, "weather_code", i), &d->icon, &txt);
            d->tmin = arr(daily, "temperature_2m_min", i);
            d->tmax = arr(daily, "temperature_2m_max", i);
            d->regen = (int)arr(daily, "precipitation_probability_max", i);
            if (n < summary_len)
                n += snprintf(summary + n, summary_len - n, M(" %s: %s, %.0f bis %.0f Grad, Regenrisiko %d%%.", " %s: %s, %.0f to %.0f degrees, chance of rain %d%%."),
                              i == 0 ? M("Heute", "Today") : i == 1 ? M("Morgen", "Tomorrow") : M("Übermorgen", "Day after tomorrow"), txt, d->tmin, d->tmax, d->regen);
        }
        ok = true;
    }
    cJSON_Delete(j);
    if (!ok) ESP_LOGW(TAG, "Wetter nicht lesbar");
    return ok;
}

// Ort -> Koordinaten ueber die kostenlose Open-Meteo-Geocoding-API
bool weather_geocode(const char *name, float *lat, float *lon, char *found, int found_len)
{
    char enc[120];
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n < (int)sizeof(enc) - 4; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '.')
            enc[n++] = *p;
        else n += snprintf(enc + n, sizeof(enc) - n, "%%%02X", *p);
    }
    enc[n] = 0;
    char url[256];
    snprintf(url, sizeof(url), "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=%s&format=json", enc, lang_code());
    esp_http_client_config_t c = { .url = url, .crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 8000 };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    char *body = NULL;
    if (esp_http_client_open(h, 0) == ESP_OK) {
        esp_http_client_fetch_headers(h);
        int cap = 4096, len = 0, r;
        body = malloc(cap);
        while (body && (r = esp_http_client_read(h, body + len, cap - 1 - len)) > 0) {
            len += r;
            if (len >= cap - 1) break;
        }
        if (body) body[len] = 0;
    }
    esp_http_client_cleanup(h);
    if (!body) return false;
    cJSON *j = cJSON_Parse(body);
    free(body);
    bool ok = false;
    const cJSON *res = j ? cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j, "results"), 0) : NULL;
    if (res) {
        const cJSON *la = cJSON_GetObjectItemCaseSensitive(res, "latitude");
        const cJSON *lo = cJSON_GetObjectItemCaseSensitive(res, "longitude");
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(res, "name");
        if (cJSON_IsNumber(la) && cJSON_IsNumber(lo)) {
            *lat = la->valuedouble;
            *lon = lo->valuedouble;
            snprintf(found, found_len, "%s", cJSON_IsString(nm) ? nm->valuestring : name);
            ok = true;
        }
    }
    cJSON_Delete(j);
    return ok;
}
