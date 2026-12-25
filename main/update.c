// Neue Firmware ueber das WLAN, siehe update.h
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "mbedtls/sha256.h"
#include "cJSON.h"
#include "lang.h"
#include "repo.h"
#include "ui.h"
#include "update.h"

static const char *TAG = "update";

#define APP_FILE   "schlaumeier.bin"
#define APP_NAME   "schlaumeier"
#define BUF_SIZE   4096
#define TRUST_S    600          // so lange darf eine neue Version ohne Internet laufen, dann gilt sie trotzdem

typedef struct { char version[16]; size_t size; uint8_t sha[32]; } release_t;

static release_t s_new;                 // version leer = keine neue
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static const esp_partition_t *s_slot;   // der freie Platz
static char s_failed[32];               // Version, die beim letzten Mal nicht richtig startete
static bool s_testing, s_running;
static volatile bool s_reached;         // GitHub war erreichbar

void update_init(void)
{
    s_slot = esp_ota_get_next_update_partition(NULL);
    esp_ota_img_states_t st;
    s_testing = esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    esp_app_desc_t d;
    if (bad && esp_ota_get_partition_description(bad, &d) == ESP_OK) {
        memcpy(s_failed, d.version, sizeof(s_failed));
        ESP_LOGW(TAG, "Version %s ist nicht richtig gestartet, ich biete sie nicht mehr an", s_failed);
    }
    if (s_testing) {
        ESP_LOGI(TAG, "Erster Start von Version %s", esp_app_get_description()->version);
        esp_register_shutdown_handler(update_keep);     // ein gewollter Neustart ist kein Fehler
    }
}

bool update_testing(void) { return s_testing; }

void update_keep(void)
{
    if (!s_testing || !s_running) return;
    s_testing = false;
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "Version %s bleibt (%s)", esp_app_get_description()->version, esp_err_to_name(err));
}

void update_back(void)
{
    if (!s_testing) return;
    ESP_LOGE(TAG, "Start misslungen, zurueck zur alten Version");
    esp_ota_mark_app_invalid_rollback_and_reboot();     // kehrt nur zurueck, wenn es keine gibt
    s_testing = false;
}

// Erreicht die neue Version GitHub, kann sie auch das naechste Update holen. Dann darf sie bleiben.
bool update_tick(void)
{
    s_running = true;
    if (!s_testing || (!s_reached && esp_timer_get_time() < TRUST_S * 1000000LL)) return false;
    update_keep();
    return true;
}

// ---- Suchen ----------------------------------------------------------------------
static bool read_sha(const char *hex, uint8_t out[32])
{
    if (strlen(hex) != 64 || strspn(hex, "0123456789abcdef") != 64) return false;
    for (int i = 0; i < 32; i++) {
        char b[3] = { hex[2 * i], hex[2 * i + 1], 0 };
        out[i] = strtoul(b, NULL, 16);
    }
    return true;
}

static bool read_manifest(const char *txt, release_t *r)
{
    cJSON *j = cJSON_Parse(txt);
    const cJSON *layout = cJSON_GetObjectItemCaseSensitive(j, "ota");
    const cJSON *ver = cJSON_GetObjectItemCaseSensitive(j, "release"), *p;
    memset(r, 0, sizeof(*r));
    if (cJSON_IsNumber(layout) && layout->valueint == UPDATE_LAYOUT && cJSON_IsString(ver) &&
        strlen(ver->valuestring) < sizeof(r->version) && strspn(ver->valuestring, "0123456789.") == strlen(ver->valuestring)) {
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(j, "parts")) {
            const cJSON *f = cJSON_GetObjectItemCaseSensitive(p, "file"), *n = cJSON_GetObjectItemCaseSensitive(p, "size");
            const cJSON *sha = cJSON_GetObjectItemCaseSensitive(p, "sha256");
            if (!cJSON_IsString(f) || strcmp(f->valuestring, APP_FILE) || !cJSON_IsNumber(n) || !cJSON_IsString(sha)) continue;
            if (n->valuedouble < 100000 || n->valuedouble > s_slot->size || !read_sha(sha->valuestring, r->sha)) continue;
            r->size = n->valuedouble;
            strcpy(r->version, ver->valuestring);
        }
    }
    cJSON_Delete(j);
    return r->version[0];
}

bool update_check(const volatile bool *abort)
{
    char *txt = repo_get("firmware/manifest.json", 8192, abort);
    if (!txt) return false;
    s_reached = true;
    release_t r = { 0 };
    // Passt die Aufteilung nicht, bleibt nur USB: dann nichts anbieten
    bool ok = s_slot && read_manifest(txt, &r) && version_cmp(r.version, esp_app_get_description()->version) > 0 &&
              strcmp(r.version, s_failed);
    free(txt);
    if (!ok) memset(&r, 0, sizeof(r));
    else ESP_LOGI(TAG, "Version %s ist da", r.version);
    taskENTER_CRITICAL(&s_mux);
    s_new = r;
    taskEXIT_CRITICAL(&s_mux);
    return true;
}

bool update_available(char *version, size_t len)
{
    taskENTER_CRITICAL(&s_mux);
    release_t r = s_new;
    taskEXIT_CRITICAL(&s_mux);
    if (version && len) snprintf(version, len, "%s", r.version);
    return r.version[0];
}

// ---- Installieren ----------------------------------------------------------------
typedef enum { UP_RUN, UP_DONE, UP_NET, UP_BAD, UP_FLASH } up_state_t;
static volatile up_state_t s_state;
static volatile int s_percent;

static up_state_t write_image(esp_http_client_handle_t h, const release_t *r)
{
    up_state_t res = UP_NET;
    esp_ota_handle_t ota = 0;
    mbedtls_sha256_context sha;
    uint8_t sum[32], *buf = heap_caps_malloc(BUF_SIZE, MALLOC_CAP_SPIRAM);
    if (!buf) return UP_FLASH;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    esp_err_t err = esp_ota_begin(s_slot, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    size_t got = 0;
    while (err == ESP_OK && got < r->size) {
        int n = esp_http_client_read(h, (char *)buf, BUF_SIZE);
        if (n <= 0 || got + n > r->size) break;
        mbedtls_sha256_update(&sha, buf, n);
        err = esp_ota_write(ota, buf, n);
        got += n;
        s_percent = got * 100ULL / r->size;
    }
    mbedtls_sha256_finish(&sha, sum);
    mbedtls_sha256_free(&sha);
    free(buf);
    if (err != ESP_OK) res = UP_FLASH;
    else if (got == r->size) res = memcmp(sum, r->sha, sizeof(sum)) ? UP_BAD : UP_DONE;
    ESP_LOGI(TAG, "%u von %u Bytes geschrieben (%s)", (unsigned)got, (unsigned)r->size, esp_err_to_name(err));
    if (res != UP_DONE) {
        if (ota) esp_ota_abort(ota);
        return res;
    }
    // Noch einmal aus dem Flash pruefen, und es muss wirklich diese Version sein
    esp_app_desc_t d;
    if (esp_ota_end(ota) != ESP_OK || esp_ota_get_partition_description(s_slot, &d) != ESP_OK ||
        strcmp(d.project_name, APP_NAME) || strcmp(d.version, r->version)) return UP_BAD;
    return esp_ota_set_boot_partition(s_slot) == ESP_OK ? UP_DONE : UP_FLASH;
}

static void install_task(void *arg)
{
    const release_t *r = arg;
    esp_http_client_config_t c = {
        .url = REPO_BASE "firmware/" APP_FILE,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .buffer_size = 4096,
        .user_agent = REPO_AGENT,
    };
    up_state_t res = UP_NET;
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (h && esp_http_client_open(h, 0) == ESP_OK) {
        esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h);
        if (status == 200) res = write_image(h, r);
        else ESP_LOGW(TAG, "HTTP %d", status);
    }
    if (h) esp_http_client_cleanup(h);
    s_state = res;
    vTaskDelete(NULL);
}

const char *update_install(void)
{
    static release_t r;
    taskENTER_CRITICAL(&s_mux);
    r = s_new;
    taskEXIT_CRITICAL(&s_mux);
    if (!r.version[0]) return T("Ich kenne keine neuere Version.", "I don’t know of a newer version.", "No conozco ninguna versión más nueva.", "Je ne connais pas de version plus récente.", "Non conosco una versione più recente.");
    update_keep();          // sonst weigert sich die IDF, den anderen Platz zu ueberschreiben
    s_state = UP_RUN;
    s_percent = 0;
    int shown = 0;
    ui_update_running(r.version, 0);
    // Interner Stack: beim Schreiben in den Flash ist der PSRAM nicht erreichbar
    if (xTaskCreatePinnedToCore(install_task, "update", 8192, &r, 4, NULL, tskNO_AFFINITY) != pdPASS) s_state = UP_FLASH;
    while (s_state == UP_RUN) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (s_percent / 10 > shown) ui_update_running(r.version, (shown = s_percent / 10) * 10);
    }
    switch (s_state) {
        case UP_DONE:
            ESP_LOGI(TAG, "Version %s ist geschrieben, Neustart", r.version);
            ui_update_running(r.version, 100);
            ui_wait_shown(3000);
            esp_restart();
        case UP_BAD:
            return T("Die neue Version ist beschädigt angekommen. Versuch es später noch einmal.", "The new version arrived damaged. Try again later.", "La nueva versión ha llegado dañada. Inténtalo más tarde.", "La nouvelle version est arrivée endommagée. Réessaie plus tard.", "La nuova versione è arrivata danneggiata. Riprova più tardi.");
        case UP_FLASH:
            return T("Ich konnte die neue Version nicht speichern.", "I couldn’t save the new version.", "No he podido guardar la nueva versión.", "Je n’ai pas pu enregistrer la nouvelle version.", "Non sono riuscito a salvare la nuova versione.");
        default:
            return T("Die Verbindung ist abgebrochen. Die alte Version läuft weiter.", "The connection was lost. The old version keeps running.", "Se ha cortado la conexión. Sigo con la versión anterior.", "La connexion a été coupée. L’ancienne version continue.", "La connessione si è interrotta. Resta la vecchia versione.");
    }
}
