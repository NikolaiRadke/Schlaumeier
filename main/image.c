// Werkzeug "bild": Fotos aus der deutschen Wikipedia. Die Wikipedia-API sucht
// den passenden Artikel und liefert dessen Hauptbild als kleines Vorschaubild
// (JPEG oder PNG). Das wird hier entpackt, in Graustufen umgerechnet und vom UI fuer
// das Schwarzweiss-Display gerastert. Kostenlos, kein Key noetig.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "stb_image.h"
#include "ui.h"
#include "image.h"
#include "lang.h"

static const char *TAG = "bild";

// Wikimedia moechte, dass Programme sich mit einem eigenen Namen melden
#define USER_AGENT "Schlaumeier/1.0 (ESP32-S3 Sprachassistent; esp_http_client)"
#define THUMB_PX   330            // Kantenlaenge; Wikimedia liefert nur Standardgroessen (330, 500, ...)
#define BODY_MAX   (256 * 1024)

static char *http_get(const char *url, int *len_out)
{
    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        .buffer_size = 4096,
        .user_agent = USER_AGENT,
        .max_redirection_count = 3,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    char *body = NULL;
    int got = 0;
    if (esp_http_client_open(h, 0) == ESP_OK) {
        esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h);
        if (status == 200) {
            body = heap_caps_malloc(BODY_MAX, MALLOC_CAP_SPIRAM);
            int r;
            while (body && (r = esp_http_client_read(h, body + got, BODY_MAX - 1 - got)) > 0) {
                got += r;
                if (got >= BODY_MAX - 1) break;
            }
            if (body) body[got] = 0;
        } else {
            ESP_LOGW(TAG, "HTTP %d", status);
        }
    } else {
        ESP_LOGW(TAG, "keine Verbindung");
    }
    esp_http_client_cleanup(h);
    if (len_out) *len_out = got;
    return body;
}

static void url_encode(const char *in, char *out, int cap)
{
    static const char *hex = "0123456789ABCDEF";
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n < cap - 4; p++) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') out[n++] = *p;
        else if (*p == ' ') out[n++] = '+';
        else { out[n++] = '%'; out[n++] = hex[*p >> 4]; out[n++] = hex[*p & 15]; }
    }
    out[n] = 0;
}

#define MAX_CAND 5
typedef struct { int rank; char url[400]; char title[96]; } cand_t;

// Suchergebnisse mit Vorschaubild, nach Rang sortiert
static int find_thumbs(const char *query, cand_t *c)
{
    char q[200], api[600];
    url_encode(query, q, sizeof(q));
    snprintf(api, sizeof(api),
             "https://%s.wikipedia.org/w/api.php?action=query&format=json&formatversion=2"
             "&generator=search&gsrsearch=%s&gsrlimit=5&prop=pageimages&piprop=thumbnail"
             "&pithumbsize=%d&redirects=1", lang_code(), q, THUMB_PX);
    int len = 0;
    char *body = http_get(api, &len);
    if (!body) return 0;
    ESP_LOGI(TAG, "Wikipedia-Antwort: %d Bytes", len);
    cJSON *j = cJSON_Parse(body);
    if (!j) {
        ESP_LOGW(TAG, "kein JSON: %.200s", body);
        free(body);
        return 0;
    }
    free(body);
    const cJSON *pages = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "query"), "pages");
    int n = 0;
    const cJSON *p;
    cJSON_ArrayForEach(p, pages) {
        const cJSON *idx = cJSON_GetObjectItemCaseSensitive(p, "index");
        const cJSON *src = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p, "thumbnail"), "source");
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(p, "title");
        ESP_LOGI(TAG, "Treffer %s: %s", cJSON_IsString(t) ? t->valuestring : "?",
                 cJSON_IsString(src) ? src->valuestring : "(kein Bild)");
        if (!cJSON_IsString(src) || !cJSON_IsString(t) || n >= MAX_CAND) continue;
        c[n].rank = cJSON_IsNumber(idx) ? idx->valueint : 999;
        snprintf(c[n].url, sizeof(c[n].url), "%s", src->valuestring);
        snprintf(c[n].title, sizeof(c[n].title), "%s", t->valuestring);
        n++;
    }
    cJSON_Delete(j);
    // nach Suchrang sortieren (wenige Eintraege: einfaches Einfuegen)
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && c[b].rank < c[b - 1].rank; b--) { cand_t t = c[b]; c[b] = c[b - 1]; c[b - 1] = t; }
    return n;
}

// Notweg, falls die Such-API nicht antwortet (z. B. zu viele Anfragen): die
// Kurzfassung des Artikels mit genau diesem Namen
static int find_summary(const char *query, cand_t *c)
{
    char t[200], url[400];
    char tmp[160];
    snprintf(tmp, sizeof(tmp), "%s", query);
    for (char *p = tmp; *p; p++) if (*p == ' ') *p = '_';
    url_encode(tmp, t, sizeof(t));
    snprintf(url, sizeof(url), "https://%s.wikipedia.org/api/rest_v1/page/summary/%s?redirect=true", lang_code(), t);
    char *body = http_get(url, NULL);
    if (!body) return 0;
    cJSON *j = cJSON_Parse(body);
    free(body);
    if (!j) return 0;
    int n = 0;
    const cJSON *src = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "thumbnail"), "source");
    const cJSON *ti = cJSON_GetObjectItemCaseSensitive(j, "title");
    if (cJSON_IsString(src)) {
        c[0].rank = 0;
        snprintf(c[0].url, sizeof(c[0].url), "%s", src->valuestring);
        snprintf(c[0].title, sizeof(c[0].title), "%s", cJSON_IsString(ti) ? ti->valuestring : query);
        n = 1;
        ESP_LOGI(TAG, "Kurzfassung %s: %s", c[0].title, c[0].url);
    }
    cJSON_Delete(j);
    return n;
}

// stb_image braucht beim Entpacken von PNG (zlib-Huffman-Tabellen auf dem Stack)
// viel mehr Stack, als die Werkzeug-Task hat; das hat den Stack ueberlaufen lassen
// und den Scheduler zerschossen. Deshalb entpackt eine eigene, kurzlebige Task
// mit grossem Stack im PSRAM.
typedef struct {
    const uint8_t *data;
    int len, w, h;
    uint8_t *out;
    SemaphoreHandle_t done;
} decode_job_t;

static void decode_task(void *arg)
{
    decode_job_t *j = arg;
    int ch = 0;
    j->out = stbi_load_from_memory(j->data, j->len, &j->w, &j->h, &ch, 2);
    xSemaphoreGive(j->done);
    vTaskSuspend(NULL);            // wird vom Aufrufer geloescht
}

static uint8_t *decode(const uint8_t *data, int len, int *w, int *h)
{
    decode_job_t j = { .data = data, .len = len, .done = xSemaphoreCreateBinary() };
    if (!j.done) return NULL;
    TaskHandle_t t = NULL;
    if (xTaskCreatePinnedToCoreWithCaps(decode_task, "bild_dec", 32 * 1024, &j, 3, &t,
                                        tskNO_AFFINITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGW(TAG, "keine Entpack-Task");
        vSemaphoreDelete(j.done);
        return NULL;
    }
    xSemaphoreTake(j.done, portMAX_DELAY);
    vTaskDeleteWithCaps(t);
    vSemaphoreDelete(j.done);
    *w = j.w;
    *h = j.h;
    return j.out;
}

// Laedt ein Bild, entpackt es und zeigt es. false, wenn das nicht klappt.
static bool load_and_show(const cand_t *c)
{
    int len = 0;
    uint8_t *data = (uint8_t *)http_get(c->url, &len);
    if (!data || len < 100) { free(data); return false; }
    // Als Graustufen mit Transparenz entpacken; durchsichtige Stellen (bei PNG)
    // werden weiss statt schwarz
    int w = 0, h = 0;
    uint8_t *gray = decode(data, len, &w, &h);
    free(data);
    if (!gray || w <= 0 || h <= 0) {
        ESP_LOGW(TAG, "nicht lesbar (%s): %s", stbi_failure_reason(), c->url);
        stbi_image_free(gray);
        return false;
    }
    for (int i = 0; i < w * h; i++) {
        int a = gray[2 * i + 1];
        gray[i] = (uint8_t)((gray[2 * i] * a + 255 * (255 - a)) / 255);
    }
    ui_show_image(c->title, gray, w, h);
    stbi_image_free(gray);
    return true;
}

bool image_show_wikipedia(const char *query, char *title, int title_len, char *err, int err_len)
{
    title[0] = 0;
    if (!query || !query[0]) { snprintf(err, err_len, "%s", M("kein Suchbegriff", "no search term")); return false; }
    cand_t *c = calloc(MAX_CAND, sizeof(cand_t));
    if (!c) { snprintf(err, err_len, "%s", M("kein Speicher", "out of memory")); return false; }
    int n = find_thumbs(query, c);
    if (n == 0) n = find_summary(query, c);
    bool ok = false;
    for (int i = 0; i < n && !ok; i++) {
        ESP_LOGI(TAG, "lade %s", c[i].url);
        if (load_and_show(&c[i])) {
            snprintf(title, title_len, "%s", c[i].title);
            ok = true;
        }
    }
    if (!ok) snprintf(err, err_len, "%s", n ? M("Foto ließ sich nicht laden.", "The photo could not be loaded.") : M("Kein passendes Foto bei Wikipedia gefunden.", "No matching photo found on Wikipedia."));
    free(c);
    return ok;
}
