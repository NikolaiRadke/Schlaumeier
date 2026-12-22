// Eigene Bilder: Liste der Namen, Werkzeug fuers Modell und Bilderrahmen (siehe pics.h)
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "epd.h"
#include "lang.h"
#include "skills.h"
#include "storage.h"
#include "ui.h"
#include "pics.h"

static const char *TAG = "bilder";

typedef struct {
    char id[PIC_ID_MAX + 1];
    char name[PIC_NAME_MAX + 1];
} pic_t;

// Hauptprogramm (Hochladen, Bilderrahmen) und Werkzeug-Task greifen beide zu
static SemaphoreHandle_t s_mx;
static EXT_RAM_BSS_ATTR pic_t s_pics[PIC_MAX];
static int s_n;
static char s_last[PIC_ID_MAX + 1];   // zuletzt im Bilderrahmen gezeigt

static void lock(void) { xSemaphoreTake(s_mx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mx); }

static void path_of(const char *id, char *out, size_t cap)
{
    snprintf(out, cap, PIC_DIR "/%s.bin", id);
}

bool pics_valid_size(unsigned len)
{
    return len > EPD_BUF_SIZE && len <= EPD_BUF_SIZE + PIC_NAME_MAX;
}

bool pics_valid_path(const char *path)
{
    size_t dl = strlen(PIC_DIR "/"), l = strlen(path);
    if (l <= dl + 4 || strncmp(path, PIC_DIR "/", dl) || strcmp(path + l - 4, ".bin")) return false;
    if (l - dl - 4 > PIC_ID_MAX) return false;
    char id[PIC_ID_MAX + 1] = "";
    memcpy(id, path + dl, l - dl - 4);
    return skills_valid_id(id);      // gleiche Regeln wie bei Skills: a-z, 0-9, _ und -
}

void pics_reload(void)
{
    if (!s_mx) s_mx = xSemaphoreCreateMutex();
    char (*files)[40] = heap_caps_calloc(PIC_MAX, 40, MALLOC_CAP_SPIRAM);
    if (!files) return;
    lock();
    s_n = 0;
    int nf = storage_list(PIC_DIR, files, PIC_MAX);
    for (int i = 0; i < nf; i++) {
        char path[64];
        snprintf(path, sizeof(path), PIC_DIR "/%s", files[i]);
        if (!pics_valid_path(path)) continue;
        pic_t *p = &s_pics[s_n];
        memset(p, 0, sizeof(*p));
        memcpy(p->id, files[i], strlen(files[i]) - 4);
        // Hinter dem Bild steht der Name
        if (storage_read_at(path, EPD_BUF_SIZE, p->name, PIC_NAME_MAX) <= 0) {
            ESP_LOGW(TAG, "%s ist unvollstaendig", files[i]);
            continue;
        }
        s_n++;
    }
    int n = s_n;
    unlock();
    free(files);
    if (n) ESP_LOGI(TAG, "%d eigene Bilder", n);
}

int pics_count(void) { return s_n; }

static bool show(const char *id, bool frame)
{
    char path[64];
    path_of(id, path, sizeof(path));
    uint8_t *b = heap_caps_malloc(EPD_BUF_SIZE, MALLOC_CAP_SPIRAM);
    bool ok = b && storage_read_at(path, 0, b, EPD_BUF_SIZE) == EPD_BUF_SIZE;
    if (ok) ui_show_picture(b, frame);
    else ESP_LOGW(TAG, "%s nicht lesbar", path);
    free(b);
    return ok;
}

bool pics_show_next(void)
{
    char id[PIC_ID_MAX + 1] = "";
    lock();
    if (s_n) {
        int next = 0;
        for (int i = 0; i < s_n; i++) if (!strcmp(s_pics[i].id, s_last)) next = (i + 1) % s_n;
        strcpy(id, s_pics[next].id);
        strcpy(s_last, id);
    }
    unlock();
    return id[0] && show(id, true);
}

// ---- Werkzeug "eigenes_bild" -------------------------------------------------------
cJSON *pics_tool(void)
{
    if (!s_n) return NULL;
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "type", "function");
    cJSON_AddStringToObject(t, "name", "eigenes_bild");
    cJSON_AddStringToObject(t, "description", M(
        "Zeigt eines der eigenen Bilder des Nutzers auf dem Display. Wähle den Namen, der zur Bitte passt.",
        "Shows one of the user's own pictures on the display. Choose the name that matches the request."));
    cJSON *par = cJSON_AddObjectToObject(t, "parameters");
    cJSON_AddStringToObject(par, "type", "object");
    cJSON *n = cJSON_AddObjectToObject(cJSON_AddObjectToObject(par, "properties"), "name");
    cJSON_AddStringToObject(n, "type", "string");
    cJSON *en = cJSON_AddArrayToObject(n, "enum");
    lock();
    for (int i = 0; i < s_n; i++) {
        bool dup = false;            // gleiche Namen nur einmal, sonst lehnt der Anbieter die Liste ab
        for (int k = 0; k < i; k++) if (!strcmp(s_pics[k].name, s_pics[i].name)) dup = true;
        if (!dup) cJSON_AddItemToArray(en, cJSON_CreateString(s_pics[i].name));
    }
    unlock();
    cJSON_AddItemToArray(cJSON_AddArrayToObject(par, "required"), cJSON_CreateString("name"));
    return t;
}

char *pics_tool_run(const char *name, bool *widget)
{
    char id[PIC_ID_MAX + 1] = "";
    lock();
    for (int i = 0; i < s_n && !id[0]; i++)
        if (!strcasecmp(s_pics[i].name, name)) strcpy(id, s_pics[i].id);
    unlock();
    cJSON *o = cJSON_CreateObject();
    if (id[0] && show(id, false)) {
        *widget = true;
        cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, M("hinweis", "note"), M("Das Bild ist zu sehen. Sag dazu höchstens einen kurzen Satz und beschreibe nichts, denn du siehst es nicht.",
            "The picture is on the display. Say at most one short sentence and don't describe it, because you can't see it."));
    } else {
        cJSON_AddStringToObject(o, M("fehler", "error"), M("Dieses Bild gibt es nicht.", "This picture does not exist."));
    }
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}
