#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "home.h"
#include "lang.h"
#include "own.h"

#ifdef HOST_TEST
#define EXT_RAM_BSS_ATTR
#define ESP_LOGI(...) ((void)0)
#else
#include "esp_attr.h"
#include "esp_log.h"
static const char *TAG = "zuhause";
#endif

EXT_RAM_BSS_ATTR home_cfg_t g_home;

// Alles, was Home Assistant schalten kann. Ob es fuer Sprache freigegeben ist, verraet die Schnittstelle nicht.
static const char NAMES[] =
    "{{ (states|selectattr('domain','in',['switch','light','cover','fan','climate','scene','script','media_player','vacuum',"
    "'input_boolean','humidifier','water_heater'])|map(attribute='name')|unique|list)[:60]|tojson }}";

// Eine Anfrage an Home Assistant, body NULL = GET. Rueckgabe: Antwort (free()) oder NULL, *status 0 = nicht erreichbar
char *home_http(const char *url, const char *body, int *status);

void home_defaults(void) { memset(&g_home, 0, sizeof(g_home)); }

bool home_apply(const char *key, const char *val)
{
    if (!strcasecmp(key, "HA_URL")) snprintf(g_home.url, sizeof(g_home.url), "%s", val);
    else if (!strcasecmp(key, "HA_TOKEN")) snprintf(g_home.token, sizeof(g_home.token), "%s", val);
    else return false;
    return true;
}

int home_dump(char *out, size_t len)
{
    size_t n = 0;
    out[0] = 0;
    if (g_home.url[0]) n += snprintf(out, len, "HA_URL=%s\n", g_home.url);
    if (n < len && g_home.token[0]) n += snprintf(out + n, len - n, "HA_TOKEN=%s\n", g_home.token);
    return n < len ? n : len - 1;
}

bool home_ready(void) { return g_home.url[0] && g_home.token[0]; }

cJSON *home_tool(void)
{
    if (!home_ready()) return NULL;
    char d[700];
    snprintf(d, sizeof(d), M(
        "Smart Home: schaltet Geraete in der Wohnung und fragt ihren Zustand ab (Steckdosen, Lampen, Heizung, Rolllaeden, Szenen, Lautsprecher). "
        "Fuer jede solche Bitte und Frage aufrufen, auch wenn du das Geraet nicht kennst. Nie sagen, dass etwas geschaltet ist, ohne dass "
        "das Werkzeug es bestaetigt hat.%s",
        "Smart home: switches devices in the home and asks for their state (plugs, lights, heating, blinds, scenes, speakers). "
        "Call it for every such request or question, even if you do not know the device. Never say that something was switched unless "
        "the tool confirmed it. The sentence must be in %s."), lang() == LANG_DE ? "" : lang_name_en());
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "type", "function");
    cJSON_AddStringToObject(t, "name", "zuhause");
    cJSON_AddStringToObject(t, "description", d);
    cJSON *p = cJSON_AddObjectToObject(t, "parameters");
    cJSON_AddStringToObject(p, "type", "object");
    cJSON *s = cJSON_AddObjectToObject(cJSON_AddObjectToObject(p, "properties"), "satz");
    cJSON_AddStringToObject(s, "type", "string");
    cJSON_AddStringToObject(s, "description", M(
        "Ein kurzer, einfacher Satz auf Deutsch, ein Auftrag je Aufruf: 'Schalte die Stehlampe ein', 'Schalte alle Lichter im Bad aus', 'Ist die Steckdose an?', 'Radio leiser' (nicht: Mach das Radio leiser), 'Radio auf 30 Prozent'",
        "One short, simple sentence, one task per call, such as 'Turn on the floor lamp', 'Turn off all lights in the bathroom', 'Is the plug on?'"));
    cJSON_AddItemToArray(cJSON_AddArrayToObject(p, "required"), cJSON_CreateString("satz"));
    return t;
}

static char *call(const char *path, cJSON *body, int *status)
{
    char url[200];
    *status = -1;
    size_t n = own_address(g_home.url, "8123", url, sizeof(url)) ? strlen(url) : 0;
    char *b = body ? cJSON_PrintUnformatted(body) : NULL, *r = NULL;
    if (n && n + strlen(path) < sizeof(url) && (b || !body)) {
        strcpy(url + n, path);
        r = home_http(url, b, status);
    }
    free(b);
    return r;
}

// Namen der Geraete als Liste, NULL = nicht zu bekommen (der Token gehoert keinem Administrator)
static cJSON *names(void)
{
    int status;
    cJSON *b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "template", NAMES);
    char *r = call("/api/template", b, &status);
    cJSON_Delete(b);
    cJSON *j = r && status == 200 ? cJSON_Parse(r) : NULL;
    free(r);
    if (j && !cJSON_IsArray(j)) { cJSON_Delete(j); j = NULL; }
    return j;
}

static char *finish(cJSON *o)
{
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

// ---- Radio und Lautsprecher -------------------------------------------------
// Name und Raum aller Lautsprecher
static const char SPEAKERS[] =
    "{{ {'n':(states.media_player|map(attribute='name')|unique|list)[:30],"
    "'r':(states.media_player|map(attribute='entity_id')|map('area_name')|select|unique|list)[:30]}|tojson }}";

static bool wordy(char c) { return isalnum((unsigned char)c) || (unsigned char)c >= 0x80; }

static bool has_word(const char *s, const char *w)
{
    size_t n = strlen(w);
    if (n < 2) return false;
    for (const char *p = s; (p = strcasestr(p, w)); p++)
        if ((p == s || !wordy(p[-1])) && !wordy(p[n])) return true;
    return false;
}

static const cJSON *speakers(void)
{
    static cJSON *s_list;
    static time_t s_until;
    time_t now = time(NULL);
    if (now < s_until && s_until - now <= 600) return s_list;
    int status;
    cJSON *b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "template", SPEAKERS);
    char *r = call("/api/template", b, &status);
    cJSON_Delete(b);
    cJSON_Delete(s_list);
    s_list = r && status == 200 ? cJSON_Parse(r) : NULL;
    free(r);
    s_until = time(NULL) + (s_list ? 600 : 300);     // auch merken, dass es gerade nicht geht: sonst wartet jedes "lauter"
    return s_list;
}

char *home_instead(const char *heard, const char *title)
{
    if (!home_ready() || !heard[0]) return NULL;
    const cJSON *l = speakers(), *it;
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(l, "n"), *room = cJSON_GetObjectItemCaseSensitive(l, "r");
    // Der Schlaumeier selbst hat kein Radio. Im Titel einer Geschichte darf das Wort vorkommen
    bool hit = has_word(heard, "radio") && !title[0];
    cJSON_ArrayForEach(it, name) if (cJSON_IsString(it) && has_word(heard, it->valuestring) && !has_word(title, it->valuestring)) hit = true;
    cJSON_ArrayForEach(it, room) if (cJSON_IsString(it) && has_word(heard, it->valuestring) && !has_word(title, it->valuestring)) hit = true;
    if (!hit) return NULL;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, M("fehler", "error"), M(
        "Nicht ausgefuehrt: Gemeint ist ein Geraet in der Wohnung, nicht du. Ruf jetzt zuhause auf, mit genau dem Namen aus der Liste. "
        "Muster: 'Radio leiser', 'Radio auf 30 Prozent', 'Schalte das Radio aus', 'Musik in der Küche leiser'.",
        "Not done: a device in the home is meant, not you. Call zuhause now, with exactly the name from the list."));
    if (name) cJSON_AddItemToObject(o, M("geraete", "devices"), cJSON_Duplicate(name, true));
    if (room) cJSON_AddItemToObject(o, M("raeume", "rooms"), cJSON_Duplicate(room, true));
    return finish(o);
}

static const char *text(const cJSON *j, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

static char *fail(const char *why)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, M("fehler", "error"), why);
    return finish(o);
}

char *home_run(const char *sentence)
{
    if (!home_ready()) return fail(M("Home Assistant ist nicht eingerichtet.", "Home Assistant is not set up."));
    if (!sentence[0]) return fail(M("Der Satz fehlt.", "The sentence is missing."));
    int status;
    cJSON *b = cJSON_CreateObject();
    cJSON_AddStringToObject(b, "text", sentence);
    cJSON_AddStringToObject(b, "language", lang_code());
    char *r = call("/api/conversation/process", b, &status);
    cJSON_Delete(b);
    if (status < 0) { free(r); return fail(M("Die Adresse von Home Assistant stimmt nicht. Aendern auf der Einrichtungsseite.", "The Home Assistant address is wrong. Change it on the setup page.")); }
    if (!status) { free(r); return fail(M("Home Assistant antwortet nicht. Ob geschaltet wurde, ist unklar.", "Home Assistant does not respond. It is unclear whether anything was switched.")); }
    if (status == 401) { free(r); return fail(M("Home Assistant lehnt den Token ab. Einen neuen auf der Einrichtungsseite eintragen.", "Home Assistant rejects the token. Enter a new one on the setup page.")); }
    cJSON *j = r && status == 200 ? cJSON_Parse(r) : NULL;
    free(r);
    const cJSON *resp = cJSON_GetObjectItemCaseSensitive(j, "response");
    const char *type = text(resp, "response_type");
    const cJSON *plain = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(resp, "speech"), "plain");
    const char *speech = text(plain, "speech");
    if (!type[0]) {
        cJSON_Delete(j);
        return fail(M("Home Assistant meldet einen Fehler.", "Home Assistant reports an error."));
    }
    cJSON *o = cJSON_CreateObject();
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(resp, "data"), *it;
    if (strcmp(type, "error")) {
        ESP_LOGI(TAG, "Home Assistant: %s", type);
        cJSON *bad = NULL;
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(data, "failed")) {
            if (!bad) bad = cJSON_AddArrayToObject(o, M("nicht_geschaltet", "not_switched"));
            cJSON_AddItemToArray(bad, cJSON_CreateString(text(it, "name")));
        }
        if (!bad) cJSON_AddBoolToObject(o, "ok", true);
        cJSON_AddStringToObject(o, M("antwort", "answer"), speech);
        cJSON_AddStringToObject(o, M("hinweis", "note"), M("Gib das in einem sehr kurzen Satz weiter.", "Pass this on in one very short sentence."));
    } else {
        const char *code = text(data, "code");
        ESP_LOGI(TAG, "Home Assistant: Fehler %s", code);
        cJSON_AddStringToObject(o, M("fehler", "error"), speech[0] ? speech : code);
        cJSON *l = !strcmp(code, "no_valid_targets") || !strcmp(code, "no_intent_match") ? names() : NULL;
        if (l) {
            cJSON_AddItemToObject(o, M("geraete", "devices"), l);
            cJSON_AddStringToObject(o, M("hinweis", "note"), M(
                "Ist eindeutig eins dieser Geraete gemeint, ruf zuhause einmal mit genau diesem Namen auf, sonst frag nach. "
                "Ist ein Geraet nicht freigegeben, geht das in Home Assistant unter Einstellungen, Sprachassistenten, Verfuegbarkeit.",
                "If one of these devices is clearly meant, call zuhause once with exactly that name, otherwise ask. "
                "If a device is not exposed, this is changed in Home Assistant under Settings, Voice assistants, Expose."));
        }
    }
    cJSON_Delete(j);
    return finish(o);
}

bool home_test(char *out, size_t len)
{
    int status;
    char *r = call("/api/config", NULL, &status);
    cJSON *j = r && status == 200 ? cJSON_Parse(r) : NULL;
    free(r);
    const char *v = text(j, "version");
    if (!v[0]) {
        if (status < 0) snprintf(out, len, "adresse");
        else if (!status) snprintf(out, len, "netz");
        else if (status == 401) snprintf(out, len, "token");
        else snprintf(out, len, "http %d", status);
        cJSON_Delete(j);
        return false;
    }
    size_t n = snprintf(out, len, "%.20s|", v);
    cJSON_Delete(j);
    cJSON *l = names(), *it;
    bool first = true;
    cJSON_ArrayForEach(it, l) {
        if (!cJSON_IsString(it) || n + strlen(it->valuestring) + 3 > len) continue;
        n += snprintf(out + n, len - n, "%s%s", first ? "" : ", ", it->valuestring);
        first = false;
    }
    cJSON_Delete(l);
    for (char *c = out; *c; c++) if ((unsigned char)*c < ' ') *c = ' ';
    return true;
}

#ifndef HOST_TEST
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"

#define REPLY_MAX (32 * 1024)      // PSRAM
#define WAIT_MS 25000              // Musik suchen und starten dauert laenger als schalten

char *home_http(const char *url, const char *body, int *status)
{
    // Weiterleitungen gehen nicht: Der Token darf nur an die eingetragene Adresse
    esp_http_client_config_t c = {
        .url = url,
        .method = body ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 8000,
        .buffer_size = 2048,
        .buffer_size_tx = 1024,
        .disable_auto_redirect = true,
    };
    *status = 0;
    esp_http_client_handle_t h = esp_http_client_init(&c);
    if (!h) return NULL;
    char auth[sizeof(g_home.token) + 8], *r = NULL;
    snprintf(auth, sizeof(auth), "Bearer %s", g_home.token);
    esp_http_client_set_header(h, "Authorization", auth);
    if (body) esp_http_client_set_header(h, "Content-Type", "application/json");
    int n = body ? strlen(body) : 0;
    if (esp_http_client_open(h, n) == ESP_OK && (!n || esp_http_client_write(h, body, n) == n)
        && esp_http_client_set_timeout_ms(h, n ? WAIT_MS : c.timeout_ms) == ESP_OK && esp_http_client_fetch_headers(h) >= 0) {
        *status = esp_http_client_get_status_code(h);
        r = heap_caps_malloc(REPLY_MAX, MALLOC_CAP_SPIRAM);
        int got = 0, k = 0;
        while (r && got < REPLY_MAX - 1 && (k = esp_http_client_read(h, r + got, REPLY_MAX - 1 - got)) > 0) got += k;
        if (r) r[got] = 0;
    }
    esp_http_client_cleanup(h);
    return r;
}
#endif
