// SD-Karte fuer MP3s (siehe card.h)
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "diskio_sdmmc.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "board.h"
#include "mp3file.h"
#include "card.h"

static const char *TAG = "karte";

#define ALBUM_MAX 400
#define TRACK_MAX 4000
#define TMP_NAME  CARD_MP3 "/.upload.tmp"
#define IO_BUF    8192

static SemaphoreHandle_t s_mx;        // Einhaengen
static SemaphoreHandle_t s_cat_mx;    // Inhaltsverzeichnis
static sdmmc_card_t *s_card;
static int s_users;
static album_t *s_albums;
static int s_n, s_total;

void card_init(void)
{
    s_mx = xSemaphoreCreateMutex();
    s_cat_mx = xSemaphoreCreateRecursiveMutex();
    card_quiet();
}

void card_quiet(void)
{
    esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE);
    esp_log_level_set("sdmmc_common", ESP_LOG_NONE);
    esp_log_level_set("sdmmc_sd", ESP_LOG_NONE);
}

card_state_t card_open(void)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    card_state_t st = CARD_OK;
    if (!s_users) {
        esp_vfs_fat_sdmmc_mount_config_t mount = {
            .format_if_mount_failed = false,
            .max_files = 3,
        };
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.max_freq_khz = SDMMC_FREQ_DEFAULT;
        sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
        slot.width = 1;
        slot.clk = PIN_SD_CLK;
        slot.cmd = PIN_SD_CMD;
        slot.d0 = PIN_SD_D0;
        slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
        esp_err_t err = esp_vfs_fat_sdmmc_mount(CARD_ROOT, &host, &slot, &mount, &s_card);
        if (err != ESP_OK) {
            // ESP_FAIL: Die Karte antwortet, aber das Dateisystem ist nicht FAT32
            st = err == ESP_FAIL ? CARD_BAD : CARD_NONE;
            s_card = NULL;
            ESP_LOGI(TAG, "%s (%s)", st == CARD_BAD ? "Karte nicht lesbar, braucht FAT32" : "keine Karte", esp_err_to_name(err));
        }
    }
    if (st == CARD_OK) s_users++;
    xSemaphoreGive(s_mx);
    return st;
}

void card_close(void)
{
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (s_users && --s_users == 0) {
        esp_vfs_fat_sdcard_unmount(CARD_ROOT, s_card);
        s_card = NULL;
    }
    xSemaphoreGive(s_mx);
}

bool card_space(uint32_t *total_mb, uint32_t *free_mb)
{
    uint64_t t = 0, f = 0;
    if (!s_card || esp_vfs_fat_info(CARD_ROOT, &t, &f) != ESP_OK) return false;
    *total_mb = t >> 20;
    *free_mb = f >> 20;
    return true;
}

// ---- Inhalt -------------------------------------------------------------------------
void card_lock(void) { xSemaphoreTakeRecursive(s_cat_mx, portMAX_DELAY); }
void card_unlock(void) { xSemaphoreGiveRecursive(s_cat_mx); }
int card_albums(const album_t **out) { if (out) *out = s_albums; return s_n; }
int card_tracks(void) { return s_total; }

static char *ps_dup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    if (d) memcpy(d, s, n);
    return d;
}

static void album_free(album_t *a)
{
    for (int i = 0; i < a->n; i++) free(a->tracks[i].file);
    free(a->tracks);
    free(a->dir);
    memset(a, 0, sizeof(*a));
}

static int by_file(const void *a, const void *b) { return name_cmp(((const track_t *)a)->file, ((const track_t *)b)->file); }

static const char *album_name(const album_t *a) { return a->dir[0] ? a->dir : a->tracks[0].file; }
static int by_name(const void *a, const void *b) { return name_cmp(album_name(a), album_name(b)); }

static bool album_add(album_t *a)
{
    if (s_n >= ALBUM_MAX) return false;
    if (s_n % 32 == 0) {
        album_t *n = heap_caps_realloc(s_albums, (s_n + 32) * sizeof(album_t), MALLOC_CAP_SPIRAM);
        if (!n) return false;
        s_albums = n;
    }
    s_albums[s_n++] = *a;
    return true;
}

// Einen Ordner einlesen, rel = Pfad unter mp3/. Direkt ueber FatFs, denn das liefert die
// Groesse gleich mit; stat() muesste den Ordner fuer jede Datei von vorn durchsuchen.
static void scan_dir(const char *drv, const char *rel, int depth)
{
    enum { PATH_LEN = 300 };
    FF_DIR *d = heap_caps_malloc(sizeof(FF_DIR), MALLOC_CAP_SPIRAM);
    FILINFO *fi = heap_caps_malloc(sizeof(FILINFO), MALLOC_CAP_SPIRAM);
    char *path = heap_caps_malloc(PATH_LEN, MALLOC_CAP_SPIRAM);
    char **subs = NULL;
    int n_subs = 0;
    album_t a = { .dir = ps_dup(rel) };
    if (d && fi && path && a.dir) {
        snprintf(path, PATH_LEN, "%s/mp3%s%s", drv, rel[0] ? "/" : "", rel);
        if (f_opendir(d, path) == FR_OK) {
            while (f_readdir(d, fi) == FR_OK && fi->fname[0]) {
                if (fi->fname[0] == '.' || (fi->fattrib & (AM_HID | AM_SYS))) continue;
                if (strlen(rel) + strlen(fi->fname) > 200) continue;
                if (fi->fattrib & AM_DIR) {
                    if (depth >= 3) continue;
                    if (n_subs % 16 == 0) {
                        char **n = heap_caps_realloc(subs, (n_subs + 16) * sizeof(char *), MALLOC_CAP_SPIRAM);
                        if (!n) break;
                        subs = n;
                    }
                    snprintf(path, PATH_LEN, "%s%s%s", rel, rel[0] ? "/" : "", fi->fname);
                    if ((subs[n_subs] = ps_dup(path))) n_subs++;
                } else if (name_is_mp3(fi->fname) && fi->fsize && s_total < TRACK_MAX) {
                    if (a.n % 32 == 0) {
                        track_t *n = heap_caps_realloc(a.tracks, (a.n + 32) * sizeof(track_t), MALLOC_CAP_SPIRAM);
                        if (!n) break;
                        a.tracks = n;
                    }
                    a.tracks[a.n].file = ps_dup(fi->fname);
                    a.tracks[a.n].size = fi->fsize;
                    if (a.tracks[a.n].file) { a.n++; s_total++; }
                }
            }
            f_closedir(d);
        }
    }
    free(d);
    free(fi);
    free(path);
    if (a.n && rel[0]) {
        qsort(a.tracks, a.n, sizeof(track_t), by_file);
        if (album_add(&a)) memset(&a, 0, sizeof(a));
    } else if (a.n) {
        // Dateien direkt in mp3/: jede ist eine eigene Geschichte
        for (int i = 0; i < a.n; i++) {
            album_t one = { .dir = ps_dup(""), .tracks = heap_caps_malloc(sizeof(track_t), MALLOC_CAP_SPIRAM) };
            if (one.dir && one.tracks) {
                one.tracks[0] = a.tracks[i];
                one.n = 1;
                a.tracks[i].file = NULL;
                if (album_add(&one)) continue;
            }
            album_free(&one);
        }
    }
    album_free(&a);
    for (int i = 0; i < n_subs; i++) {
        scan_dir(drv, subs[i], depth + 1);
        free(subs[i]);
    }
    free(subs);
}

void card_scan(void)
{
    card_state_t st = card_open();
    card_lock();
    for (int i = 0; i < s_n; i++) album_free(&s_albums[i]);
    free(s_albums);
    s_albums = NULL;
    s_n = s_total = 0;
    if (st == CARD_OK) {
        char drv[4];
        snprintf(drv, sizeof(drv), "%u:", ff_diskio_get_pdrv_card(s_card) % 10u);
        unlink(TMP_NAME);                   // Rest eines Uploads, bei dem der Strom weg war
        scan_dir(drv, "", 0);
        if (s_n) qsort(s_albums, s_n, sizeof(album_t), by_name);
        ESP_LOGI(TAG, "%d MP3s in %d Ordnern oder einzeln", s_total, s_n);
    }
    card_unlock();
    if (st == CARD_OK) card_close();
}

// ---- Aendern ------------------------------------------------------------------------
static char *full(const char *rel)
{
    size_t n = strlen(CARD_MP3) + strlen(rel) + 2;
    char *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    if (p) snprintf(p, n, CARD_MP3 "/%s", rel);
    return p;
}

bool card_delete(const char *rel)
{
    char *p = name_valid_path(rel) ? full(rel) : NULL;
    bool ok = p && unlink(p) == 0;
    // Leere Ordner darueber gleich mit; rmdir laesst volle stehen
    for (char *s; ok && (s = strrchr(p, '/')) && s > p + strlen(CARD_MP3);) {
        *s = 0;
        if (rmdir(p) != 0) break;
    }
    free(p);
    return ok;
}

static int s_put = -1;
static char *s_put_path;
static uint8_t *s_put_io;

const char *card_put_begin(const char *rel, uint32_t len)
{
    if (s_put >= 0) return "beschaeftigt";
    if (!name_valid_path(rel)) return "Name";
    uint32_t total, free_mb;
    if (card_space(&total, &free_mb) && free_mb < (len >> 20) + 2) return "voll";
    free(s_put_path);
    s_put_path = full(rel);
    // Im internen RAM: aus dem PSRAM kann die Karte nur einzelne Sektoren schreiben
    s_put_io = heap_caps_malloc(IO_BUF, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_put_path || !s_put_io) { free(s_put_io); s_put_io = NULL; return "Speicher"; }
    mkdir(CARD_MP3, 0775);
    for (char *s = s_put_path + strlen(CARD_MP3) + 1; (s = strchr(s, '/')); s++) {
        *s = 0;
        mkdir(s_put_path, 0775);
        *s = '/';
    }
    s_put = open(TMP_NAME, O_WRONLY | O_CREAT | O_TRUNC, 0664);
    if (s_put < 0) {
        ESP_LOGE(TAG, "Hilfsdatei laesst sich nicht anlegen (errno %d)", errno);
        free(s_put_io);
        s_put_io = NULL;
        return "Karte";
    }
    return NULL;
}

bool card_put_write(const uint8_t *data, size_t len)
{
    while (len) {
        size_t n = len < IO_BUF ? len : IO_BUF;
        memcpy(s_put_io, data, n);
        if (write(s_put, s_put_io, n) != (ssize_t)n) return false;
        data += n;
        len -= n;
    }
    return true;
}

bool card_put_end(bool keep)
{
    if (s_put < 0) return false;
    bool ok = close(s_put) == 0 && keep;
    s_put = -1;
    free(s_put_io);
    s_put_io = NULL;
    if (ok) {
        unlink(s_put_path);             // gibt es sie schon, wird sie ersetzt
        ok = rename(TMP_NAME, s_put_path) == 0;
    }
    if (!ok) unlink(TMP_NAME);
    return ok;
}
