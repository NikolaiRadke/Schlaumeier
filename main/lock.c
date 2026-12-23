#include <string.h>
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "mbedtls/pkcs5.h"
#include "lock.h"

static const char *TAG = "sperre";

#define ROUNDS 5000
#define FREE_TRIES 5          // danach Pause: 30 s, 1 min, 2 min ... hoechstens 15 min
#define WAIT_FIRST_S 30
#define WAIT_MAX_S 900

static uint8_t s_salt[16], s_hash[32];
static bool s_set, s_open;
static uint8_t s_fails;       // steht im NVS, damit ein Neustart die Pause nicht abkuerzt
static int64_t s_last_fail_us;

static bool derive(const char *pw, const uint8_t *salt, uint8_t *out)
{
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char *)pw, strlen(pw),
                                         salt, sizeof(s_salt), ROUNDS, sizeof(s_hash), out) == 0;
}

void lock_init(void)
{
    nvs_handle_t h;
    if (nvs_open("lock", NVS_READONLY, &h) != ESP_OK) return;   // noch nie ein Passwort gesetzt
    size_t ns = sizeof(s_salt), nh = sizeof(s_hash);
    s_set = nvs_get_blob(h, "salt", s_salt, &ns) == ESP_OK && ns == sizeof(s_salt) &&
            nvs_get_blob(h, "hash", s_hash, &nh) == ESP_OK && nh == sizeof(s_hash);
    nvs_get_u8(h, "fails", &s_fails);
    nvs_close(h);
}

bool lock_is_set(void) { return s_set; }
bool lock_is_open(void) { return !s_set || s_open; }
void lock_close(void) { s_open = false; }

int lock_wait_s(void)
{
    if (s_fails < FREE_TRIES) return 0;
    int n = s_fails - FREE_TRIES;
    int need = n >= 5 ? WAIT_MAX_S : WAIT_FIRST_S << n;
    // Nach einem Neustart ist s_last_fail_us 0: die Pause beginnt dann von vorn
    int left = need - (int)((esp_timer_get_time() - s_last_fail_us) / 1000000);
    return left > 0 ? left : 0;
}

static void save_fails(void)
{
    nvs_handle_t h;
    if (nvs_open("lock", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "fails", s_fails);
    nvs_commit(h);
    nvs_close(h);
}

bool lock_try(const char *pw)
{
    if (!s_set) return true;
    if (lock_wait_s()) return false;
    uint8_t h[sizeof(s_hash)];
    if (!derive(pw, s_salt, h)) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < sizeof(h); i++) diff |= h[i] ^ s_hash[i];
    if (diff == 0) {
        s_open = true;
        if (s_fails) { s_fails = 0; save_fails(); }
        return true;
    }
    if (s_fails < 255) s_fails++;
    s_last_fail_us = esp_timer_get_time();
    save_fails();
    ESP_LOGW(TAG, "Falsches Passwort (%d. Versuch)", s_fails);
    return false;
}

bool lock_set(const char *pw)
{
    uint8_t salt[sizeof(s_salt)], hash[sizeof(s_hash)];
    bool set = pw[0] != 0;
    if (set) {
        esp_fill_random(salt, sizeof(salt));
        if (!derive(pw, salt, hash)) return false;
    }
    nvs_handle_t h;
    if (nvs_open("lock", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err;
    if (set) {
        err = nvs_set_blob(h, "salt", salt, sizeof(salt));
        if (err == ESP_OK) err = nvs_set_blob(h, "hash", hash, sizeof(hash));
        if (err == ESP_OK) err = nvs_set_u8(h, "fails", 0);
    } else {
        err = nvs_erase_all(h);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Passwort nicht gespeichert (%s)", esp_err_to_name(err));
        return false;
    }
    if (set) { memcpy(s_salt, salt, sizeof(salt)); memcpy(s_hash, hash, sizeof(hash)); }
    s_set = set;
    s_open = true;       // wer es gerade gesetzt hat, bleibt angemeldet
    s_fails = 0;
    ESP_LOGI(TAG, "Passwort %s", set ? "gesetzt" : "entfernt");
    return true;
}
