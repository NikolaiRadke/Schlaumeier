// Dateien aus dem GitHub-Repo, siehe repo.h
#include <stdbool.h>
#include <stdlib.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "repo.h"

static const char *TAG = "repo";

char *repo_get(const char *file, size_t max, const volatile bool *abort)
{
    char url[160];
    snprintf(url, sizeof(url), REPO_BASE "%s", file);
    esp_http_client_config_t c = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 10000,
        .buffer_size = 2048,
        .user_agent = REPO_AGENT,
    };
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    char *buf = NULL;
    if (esp_http_client_open(h, 0) != ESP_OK) {
        ESP_LOGW(TAG, "%s: keine Verbindung", file);
    } else {
        esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h), r = 0;
        size_t got = 0;
        if (status != 200) ESP_LOGW(TAG, "%s: HTTP %d", file, status);
        else buf = heap_caps_malloc(max, MALLOC_CAP_SPIRAM);
        while (buf && !*abort && got < max - 1 && (r = esp_http_client_read(h, buf + got, max - 1 - got)) > 0) got += r;
        if (buf) buf[got] = 0;
        if (buf && (*abort || r < 0 || !esp_http_client_is_complete_data_received(h))) { free(buf); buf = NULL; }
    }
    esp_http_client_cleanup(h);
    return buf;
}

int version_cmp(const char *a, const char *b)
{
    for (int i = 0; i < 4; i++) {
        char *ea, *eb;
        long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);
        if (x != y) return x > y ? 1 : -1;
        a = *ea == '.' ? ea + 1 : ea;
        b = *eb == '.' ? eb + 1 : eb;
    }
    return 0;
}
