// Dateien des Schlaumeiers: LittleFS in der Flash-Partition "daten" (uebersteht
// Resets und Stromausfall).
#include <sys/stat.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <dirent.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_littlefs.h"
#include "esp_partition.h"
#include "storage.h"

static const char *TAG = "speicher";
#define PART_LABEL "daten"
static bool s_ok = false;
static SemaphoreHandle_t s_mx;   // ein Schreibvorgang nach dem anderen

static void lock(void) { if (s_mx) xSemaphoreTakeRecursive(s_mx, portMAX_DELAY); }
static void unlock(void) { if (s_mx) xSemaphoreGiveRecursive(s_mx); }

// Puffer leeren und die Daten wirklich in den Speicher bringen, dann schliessen
static bool close_synced(FILE *f)
{
    bool ok = fflush(f) == 0;
    ok &= fsync(fileno(f)) == 0;
    ok &= fclose(f) == 0;
    return ok;
}

bool storage_init(void)
{
    if (!s_mx) s_mx = xSemaphoreCreateRecursiveMutex();
    esp_vfs_littlefs_conf_t conf = {
        .base_path = DATA_ROOT,
        .partition_label = PART_LABEL,
        .format_if_mount_failed = true,   // beim allerersten Start ist die Partition leer
        .dont_mount = false,
    };
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Flash-Speicher nicht nutzbar (%s)", esp_err_to_name(err));
        return false;
    }
    s_ok = true;
    size_t total = 0, used = 0;
    esp_littlefs_info(PART_LABEL, &total, &used);
    ESP_LOGI(TAG, "Flash-Speicher: %u von %u KB belegt", (unsigned)(used / 1024), (unsigned)(total / 1024));
    return true;
}

bool storage_ok(void) { return s_ok; }

int storage_free_kb(void)
{
    size_t total = 0, used = 0;
    if (!s_ok || esp_littlefs_info(PART_LABEL, &total, &used) != ESP_OK) return -1;
    return (int)((total - used) / 1024);
}

// Vor dem Ausschalten: laufende Schreibvorgaenge abwarten, dann aushaengen
void storage_unmount(void)
{
    lock();
    if (s_ok) {
        s_ok = false;
        esp_err_t err = esp_vfs_littlefs_unregister(PART_LABEL);
        ESP_LOGI(TAG, "Flash-Speicher ausgehaengt (%s)", esp_err_to_name(err));
    }
    unlock();
}

// Die ganze Partition loeschen, nicht nur neu formatieren: sonst stuenden WLAN-Passwort und
// Keys weiter lesbar im Flash. Beim naechsten Start legt storage_init sie leer neu an.
void storage_erase(void)
{
    storage_unmount();
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PART_LABEL);
    if (!p) { ESP_LOGE(TAG, "Partition nicht gefunden"); return; }
    const size_t step = 64 * 1024;
    for (size_t off = 0; off < p->size; off += step) {
        size_t n = p->size - off < step ? p->size - off : step;
        esp_err_t err = esp_partition_erase_range(p, off, n);
        if (err != ESP_OK) ESP_LOGE(TAG, "Loeschen bei 0x%x: %s", (unsigned)off, esp_err_to_name(err));
        vTaskDelay(1);   // andere Tasks (Display) laufen lassen
    }
    ESP_LOGW(TAG, "Flash-Speicher geloescht");
}

static void full_path(const char *name, char *out, size_t n)
{
    snprintf(out, n, "%s/%s", DATA_ROOT, name);
}

char *storage_read(const char *name, size_t *len)
{
    lock();
    if (!s_ok) { unlock(); return NULL; }
    char path[96];
    full_path(name, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) { unlock(); return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 64 * 1024) { fclose(f); unlock(); return NULL; }
    // Groessere Dateien in den PSRAM, der interne RAM ist knapp
    char *buf = n > 2048 ? heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM) : malloc(n + 1);
    if (!buf) { fclose(f); unlock(); return NULL; }
    size_t r = fread(buf, 1, n, f);
    fclose(f);
    unlock();
    buf[r] = 0;
    if (len) *len = r;
    return buf;
}

int storage_read_at(const char *name, size_t off, void *buf, size_t len)
{
    lock();
    char path[96];
    full_path(name, path, sizeof(path));
    FILE *f = s_ok ? fopen(path, "rb") : NULL;
    int r = -1;
    if (f) {
        if (fseek(f, off, SEEK_SET) == 0) r = fread(buf, 1, len, f);
        fclose(f);
    }
    unlock();
    return r;
}

bool storage_write(const char *name, const char *text)
{
    lock();
    bool ok = false;
    char path[96];
    full_path(name, path, sizeof(path));
    FILE *f = s_ok ? fopen(path, "wb") : NULL;
    if (f) {
        ok = fputs(text, f) >= 0;
        ok &= close_synced(f);
    }
    unlock();
    return ok;
}

static bool write_bin(const char *name, const void *data, size_t len);
bool storage_write_bin(const char *name, const void *data, size_t len)
{
    lock();
    bool ok = s_ok && write_bin(name, data, len);
    unlock();
    return ok;
}

static bool write_bin(const char *name, const void *data, size_t len)
{
    char path[96];
    full_path(name, path, sizeof(path));
    char *slash = strrchr(path, '/');
    if (slash && slash > path + strlen(DATA_ROOT)) {   // Unterordner anlegen, falls noetig
        *slash = 0;
        mkdir(path, 0775);
        *slash = '/';
    }
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok &= close_synced(f);
    return ok;
}

// Sicher schreiben: erst in eine Hilfsdatei, dann austauschen. Geht dabei
// etwas schief, bleibt die alte Datei unversehrt.
static bool write_safe(const char *name, const char *text);
bool storage_write_safe(const char *name, const char *text)
{
    lock();
    bool ok = s_ok && write_safe(name, text);
    unlock();
    return ok;
}

static bool write_safe(const char *name, const char *text)
{
    char path[96], tmp[100];
    full_path(name, path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.neu", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { ESP_LOGE(TAG, "%s.neu laesst sich nicht anlegen (errno %d)", name, errno); return false; }
    size_t len = strlen(text);
    bool ok = fwrite(text, 1, len, f) == len;
    ok &= close_synced(f);
    if (!ok) { ESP_LOGE(TAG, "Schreiben von %s fehlgeschlagen (errno %d)", name, errno); remove(tmp); return false; }
    // LittleFS ersetzt beim Umbenennen die alte Datei in einem Schritt
    if (rename(tmp, path) == 0) return true;
    if (remove(path) != 0 && errno != ENOENT) ESP_LOGW(TAG, "Loeschen von %s: errno %d", name, errno);
    if (rename(tmp, path) != 0) {
        // Nie ohne Datei dastehen: dann eben direkt schreiben
        ESP_LOGE(TAG, "Umbenennen von %s fehlgeschlagen (errno %d), schreibe direkt", name, errno);
        f = fopen(path, "wb");
        ok = f && fwrite(text, 1, len, f) == len;
        if (f) ok &= close_synced(f);
        if (ok) remove(tmp);
        else ESP_LOGE(TAG, "Auch direktes Schreiben von %s fehlgeschlagen (errno %d)", name, errno);
        return ok;
    }
    return true;
}

bool storage_append_line(const char *name, const char *line)
{
    lock();
    bool ok = false;
    char path[96];
    full_path(name, path, sizeof(path));
    FILE *f = s_ok ? fopen(path, "ab") : NULL;
    if (f) {
        ok = fprintf(f, "%s\n", line) >= 0;
        ok &= close_synced(f);
    }
    unlock();
    return ok;
}

static bool contains_ci(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (!n) return false;
    for (; *hay; hay++)
        if (strncasecmp(hay, needle, n) == 0) return true;
    return false;
}

int storage_remove_lines(const char *name, const char *needle)
{
    lock();
    char *txt = storage_read(name, NULL);
    if (!txt) { unlock(); return 0; }
    size_t cap = strlen(txt) + 1;
    char *out = calloc(1, cap);
    if (!out) { unlock(); free(txt); return 0; }
    int removed = 0;
    char *save = NULL;
    for (char *line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (contains_ci(line, needle)) { removed++; continue; }
        strcat(out, line);
        strcat(out, "\n");
    }
    if (removed) storage_write(name, out);
    unlock();
    free(out);
    free(txt);
    return removed;
}

// Dateinamen in einem Unterordner (nur regulaere Dateien), hoechstens max, je hoechstens 39 Zeichen
int storage_list(const char *dir, char names[][40], int max)
{
    lock();
    int n = 0;
    char path[96];
    full_path(dir, path, sizeof(path));
    DIR *d = s_ok ? opendir(path) : NULL;
    if (d) {
        struct dirent *e;
        while (n < max && (e = readdir(d))) {
            if (e->d_type == DT_DIR || e->d_name[0] == '.' || strlen(e->d_name) >= 40) continue;
            strcpy(names[n++], e->d_name);
        }
        closedir(d);
    }
    unlock();
    return n;
}

bool storage_exists(const char *name)
{
    lock();
    char path[96];
    full_path(name, path, sizeof(path));
    struct stat st;
    bool ok = s_ok && stat(path, &st) == 0;
    unlock();
    return ok;
}

bool storage_remove(const char *name)
{
    lock();
    char path[96];
    full_path(name, path, sizeof(path));
    bool ok = s_ok && unlink(path) == 0;
    unlock();
    return ok;
}

bool storage_rename(const char *from, const char *to)
{
    lock();
    char a[96], b[96];
    full_path(from, a, sizeof(a));
    full_path(to, b, sizeof(b));
    bool ok = s_ok && rename(a, b) == 0;
    unlock();
    return ok;
}
