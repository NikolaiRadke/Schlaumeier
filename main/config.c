#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include "esp_log.h"
#include "esp_attr.h"
#include "nvs.h"
#include "storage.h"
#include "config.h"
#include "models.h"
#include "own.h"
#include "home.h"
#include "lang.h"

static const char *TAG = "config";
config_t g_cfg;
EXT_RAM_BSS_ATTR cal_cfg_t g_cal;

static void trim(char *s)
{
    char *p = s;
    while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    int n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}

static void copy(char *dst, size_t n, const char *src)
{
    strncpy(dst, src, n - 1);
    dst[n - 1] = 0;
}

static void defaults(void)
{
    memset(&g_cfg, 0, sizeof(g_cfg));
    memset(g_cal.name, 0, sizeof(g_cal.name));
    memset(g_cal.url, 0, sizeof(g_cal.url));
    own_defaults();
    home_defaults();
    copy(g_cfg.stimme, sizeof(g_cfg.stimme), "marin");
    copy(g_cfg.anbieter, sizeof(g_cfg.anbieter), "openai");
    copy(g_cfg.sprache, sizeof(g_cfg.sprache), "de");
    copy(g_cfg.gemini_stimme, sizeof(g_cfg.gemini_stimme), "Kore");
    copy(g_cfg.mistral_stimme, sizeof(g_cfg.mistral_stimme), "voice_481");
    copy(g_cfg.zeitzone, sizeof(g_cfg.zeitzone), "CET-1CEST,M3.5.0,M10.5.0/3");
    copy(g_cfg.ort_name, sizeof(g_cfg.ort_name), "Berlin");
    g_cfg.ort_lat = 52.52f;
    g_cfg.ort_lon = 13.41f;
    g_cfg.tageslimit = 10;
    g_cfg.budget_monat = 3.0f;
    g_cfg.lautstaerke = 70;
    g_cfg.mikro_db = 36;
    g_cfg.ruhe_bis_stunde = 7;
    copy(g_cfg.suche, sizeof(g_cfg.suche), "an");
    g_cfg.rueckfrage = true;
    g_cfg.bilderrahmen = 5;
    copy(g_cfg.wakeword, sizeof(g_cfg.wakeword), "eigenes");
}

// Leer = automatisch aus der Modell-Liste. Bis 0.9.7 standen die Vorgaben manchmal als
// feste Werte in der Datei; die sollen nicht fuer immer festgenagelt bleiben.
static void copy_model(char dst[MODEL_NAME_LEN], const char *val)
{
    copy(dst, MODEL_NAME_LEN, model_is_old_default(val) ? "" : val);
}

static bool on_value(const char *val)
{
    return strcasecmp(val, "aus") && strcasecmp(val, "nein") && strcmp(val, "0") && val[0];
}

static void apply(const char *key, const char *val)
{
    int kn = 0;
    char kpart[8] = "";
    if (sscanf(key, "KALENDER%d_%7s", &kn, kpart) == 2 && kn >= 1 && kn <= CAL_N) {
        if (!strcasecmp(kpart, "NAME")) copy(g_cal.name[kn - 1], sizeof(g_cal.name[0]), val);
        else if (!strcasecmp(kpart, "URL")) copy(g_cal.url[kn - 1], sizeof(g_cal.url[0]), val);
        g_cal.version++;
        return;
    }
    if (!strcasecmp(key, "WLAN_SSID")) copy(g_cfg.wlan_ssid, sizeof(g_cfg.wlan_ssid), val);
    else if (!strcasecmp(key, "WLAN_PASSWORT")) copy(g_cfg.wlan_pass, sizeof(g_cfg.wlan_pass), val);
    else if (!strcasecmp(key, "OPENAI_KEY")) copy(g_cfg.openai_key, sizeof(g_cfg.openai_key), val);
    else if (!strcasecmp(key, "ANBIETER")) { copy(g_cfg.anbieter, sizeof(g_cfg.anbieter), val); for (char *c = g_cfg.anbieter; *c; c++) *c = tolower((unsigned char)*c); }
    else if (!strcasecmp(key, "SPRACHE")) { copy(g_cfg.sprache, sizeof(g_cfg.sprache), val); for (char *c = g_cfg.sprache; *c; c++) *c = tolower((unsigned char)*c); }
    else if (!strcasecmp(key, "GEMINI_KEY")) copy(g_cfg.gemini_key, sizeof(g_cfg.gemini_key), val);
    else if (!strcasecmp(key, "MISTRAL_KEY")) copy(g_cfg.mistral_key, sizeof(g_cfg.mistral_key), val);
    else if (!strcasecmp(key, "GEMINI_MODELL")) copy_model(g_cfg.gemini_modell, val);
    else if (!strcasecmp(key, "GEMINI_STIMME")) copy(g_cfg.gemini_stimme, sizeof(g_cfg.gemini_stimme), val);
    else if (!strcasecmp(key, "MISTRAL_MODELL")) copy_model(g_cfg.mistral_modell, val);
    else if (!strcasecmp(key, "MISTRAL_STIMME")) copy(g_cfg.mistral_stimme, sizeof(g_cfg.mistral_stimme), val);
    else if (!strcasecmp(key, "MODELL")) copy_model(g_cfg.modell, val);
    else if (!strcasecmp(key, "STIMME")) copy(g_cfg.stimme, sizeof(g_cfg.stimme), val);
    else if (!strcasecmp(key, "ORT")) copy(g_cfg.ort_name, sizeof(g_cfg.ort_name), val);
    else if (!strcasecmp(key, "ORT_LAT")) g_cfg.ort_lat = strtof(val, NULL);
    else if (!strcasecmp(key, "ORT_LON")) g_cfg.ort_lon = strtof(val, NULL);
    else if (!strcasecmp(key, "ZEITZONE")) copy(g_cfg.zeitzone, sizeof(g_cfg.zeitzone), val);
    else if (!strcasecmp(key, "TAGESLIMIT")) g_cfg.tageslimit = atoi(val);
    else if (!strcasecmp(key, "BUDGET_MONAT")) g_cfg.budget_monat = strtof(val, NULL);
    else if (!strcasecmp(key, "LAUTSTAERKE")) g_cfg.lautstaerke = atoi(val);
    else if (!strcasecmp(key, "MIKRO_DB")) g_cfg.mikro_db = atoi(val);
    else if (!strcasecmp(key, "RUHE_BIS")) g_cfg.ruhe_bis_stunde = atoi(val);
    else if (!strcasecmp(key, "PERSOENLICHKEIT")) copy(g_cfg.persoenlichkeit, sizeof(g_cfg.persoenlichkeit), val);
    else if (!strcasecmp(key, "SUCHE")) copy(g_cfg.suche, sizeof(g_cfg.suche), val);
    else if (!strcasecmp(key, "WAKEWORD")) copy(g_cfg.wakeword, sizeof(g_cfg.wakeword),
        strcasestr(val, "hallo") ? "hallo_esp" : strcasestr(val, "hi") ? "hi_esp" :
        strcasestr(val, "schlau") ? "schlaumeier" : "eigenes");
    else if (!strcasecmp(key, "EMPFINDLICHKEIT")) {
        int e = atoi(val);
        g_cfg.empfindlichkeit = e < -4 ? -4 : e > 4 ? 4 : e;
    }
    else if (!strcasecmp(key, "PERSONEN")) copy(g_cfg.personen, sizeof(g_cfg.personen), val);
    else if (!strcasecmp(key, "RUECKFRAGE")) g_cfg.rueckfrage = strcasecmp(val, "aus") && strcasecmp(val, "nein") && strcmp(val, "0");
    else if (!strcasecmp(key, "KINDER")) g_cfg.kinder = on_value(val);
    else if (!strcasecmp(key, "KINDER_SUCHE")) g_cfg.kinder_suche = on_value(val);
    else if (!strcasecmp(key, "KINDER_BILDER")) g_cfg.kinder_bilder = on_value(val);
    else if (!strcasecmp(key, "BILDERRAHMEN")) {   // Minuten oder "aus"
        int m = atoi(val);
        g_cfg.bilderrahmen = m < 0 ? 0 : m > 120 ? 120 : m;
    }
    else if (!strcasecmp(key, "HALTESTELLEN") || !strcasecmp(key, "HALTESTELLE")) copy(g_cfg.haltestellen, sizeof(g_cfg.haltestellen), val);
    else if (!strcasecmp(key, "HEIM_ADRESSE")) copy(g_cfg.heim_adresse, sizeof(g_cfg.heim_adresse), val);
    else if (!strcasecmp(key, "HEIM_LAT")) g_cfg.heim_lat = strtof(val, NULL);
    else if (!strcasecmp(key, "HEIM_LON")) g_cfg.heim_lon = strtof(val, NULL);
    else if (!strcasecmp(key, "SUCHMODELL")) copy_model(g_cfg.suchmodell, val);
    else if (!own_apply(key, val) && !home_apply(key, val)) ESP_LOGW(TAG, "unbekannter Eintrag: %s", key);
}

// schlaumeier.txt hat Vorrang; die Einstellungen werden zusaetzlich im NVS
// gesichert, damit das Geraet auch startet, wenn die Datei fehlt.
static void nvs_sync(bool from_file)
{
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) != ESP_OK) return;
    if (from_file) {
        nvs_set_str(h, "ssid", g_cfg.wlan_ssid);
        nvs_set_str(h, "pass", g_cfg.wlan_pass);
        nvs_set_str(h, "key", g_cfg.openai_key);
        nvs_set_str(h, "gkey", g_cfg.gemini_key);
        nvs_set_str(h, "mkey", g_cfg.mistral_key);
        nvs_set_str(h, "anb", g_cfg.anbieter);
        nvs_set_str(h, "lang", g_cfg.sprache);
        nvs_commit(h);
    } else {
        size_t n = sizeof(g_cfg.wlan_ssid); nvs_get_str(h, "ssid", g_cfg.wlan_ssid, &n);
        n = sizeof(g_cfg.wlan_pass); nvs_get_str(h, "pass", g_cfg.wlan_pass, &n);
        n = sizeof(g_cfg.openai_key); nvs_get_str(h, "key", g_cfg.openai_key, &n);
        n = sizeof(g_cfg.gemini_key); nvs_get_str(h, "gkey", g_cfg.gemini_key, &n);
        n = sizeof(g_cfg.mistral_key); nvs_get_str(h, "mkey", g_cfg.mistral_key, &n);
        n = sizeof(g_cfg.anbieter); nvs_get_str(h, "anb", g_cfg.anbieter, &n);
        n = sizeof(g_cfg.sprache); nvs_get_str(h, "lang", g_cfg.sprache, &n);
    }
    nvs_close(h);
}

// Vollstaendige Sicherung von schlaumeier.txt im Flash. Ist die Datei auf der Karte
// kaputt (z. B. Strom weg beim Schreiben) oder fehlt sie, kommt sie von hier zurueck.
static void backup_save(const char *txt)
{
    size_t len = strlen(txt);
    if (!len || len > 7900) return;
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) != ESP_OK) return;
    size_t n = 0;
    char *old = NULL;
    if (nvs_get_blob(h, "txt", NULL, &n) == ESP_OK && n == len + 1 && (old = malloc(n)) &&
        nvs_get_blob(h, "txt", old, &n) == ESP_OK && !memcmp(old, txt, n)) {
        free(old); nvs_close(h); return;   // unveraendert: Flash schonen
    }
    free(old);
    if (nvs_set_blob(h, "txt", txt, len + 1) == ESP_OK && nvs_commit(h) == ESP_OK)
        ESP_LOGI(TAG, "Sicherung der Einstellungen im Flash aktualisiert (%u Bytes)", (unsigned)len);
    else ESP_LOGW(TAG, "Sicherung der Einstellungen im Flash fehlgeschlagen");
    nvs_close(h);
}

static char *backup_load(void)
{
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) != ESP_OK) return NULL;
    size_t n = 0;
    char *t = NULL;
    if (nvs_get_blob(h, "txt", NULL, &n) == ESP_OK && n > 1 && (t = malloc(n + 1))) {
        if (nvs_get_blob(h, "txt", t, &n) == ESP_OK) t[n] = 0;
        else { free(t); t = NULL; }
    }
    nvs_close(h);
    return t;
}

// Text Zeile fuer Zeile auf g_cfg anwenden. Zerstoert den Text. Gibt die Zahl der Eintraege zurueck.
static int parse_text(char *txt, int *lines_out)
{
    int lines = 0, entries = 0;
    char *save = NULL;
    char *start = strncmp(txt, "\xEF\xBB\xBF", 3) ? txt : txt + 3;   // UTF-8-BOM
    for (char *line = strtok_r(start, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        lines++;
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) { ESP_LOGW(TAG, "Zeile %d ohne '=' uebersprungen (%d Zeichen)", lines, (int)strlen(line)); continue; }
        *eq = 0;
        char *key = line, *val = eq + 1;
        trim(key);
        trim(val);
        apply(key, val);
        entries++;
    }
    if (lines_out) *lines_out = lines;
    return entries;
}

static bool has_any_key(const char *txt);
static bool has_value(const char *txt, const char *key);

// Datei in UTF-16 gespeichert (manche Editoren unter Windows)? Dann nach UTF-8 umwandeln.
static void utf16_to_utf8(char *t, size_t *len)
{
    unsigned char *u = (unsigned char *)t;
    size_t n = *len;
    bool le = n >= 2 && u[0] == 0xFF && u[1] == 0xFE, be = n >= 2 && u[0] == 0xFE && u[1] == 0xFF;
    if (!le && !be) {
        // ohne BOM: viele Nullbytes an ungeraden Stellen = UTF-16 LE
        size_t zeros = 0, text = 0;
        for (size_t i = 1; i < n; i += 2) if (!u[i]) zeros++;
        for (size_t i = 0; i < n; i += 2) if (u[i]) text++;
        if (n < 8 || zeros < n / 4 || text < n / 8) return;   // lauter Nullen = kaputt, nicht UTF-16
        le = true;
    }
    ESP_LOGW(TAG, "schlaumeier.txt ist UTF-16, wandle um");
    size_t o = 0;
    for (size_t i = (u[0] == 0xFF || u[0] == 0xFE) ? 2 : 0; i + 1 < n; i += 2) {
        unsigned cp = le ? (u[i] | (u[i + 1] << 8)) : ((u[i] << 8) | u[i + 1]);
        if (cp < 0x80) t[o++] = cp;
        else if (cp < 0x800) { t[o++] = 0xC0 | (cp >> 6); t[o++] = 0x80 | (cp & 0x3F); }
        else { t[o++] = 0xE0 | (cp >> 12); t[o++] = 0x80 | ((cp >> 6) & 0x3F); t[o++] = 0x80 | (cp & 0x3F); }
        // o waechst hoechstens 1,5-mal so schnell wie i: bleibt hinter i, also kein Ueberschreiben
    }
    t[o] = 0;
    *len = o;
}

bool config_load(void)
{
    defaults();
    size_t len = 0;
    char *txt = storage_read("schlaumeier.txt", &len);
    int entries = -1;
    if (txt) {
        utf16_to_utf8(txt, &len);
        char *copy_txt = strdup(txt);
        {   // Dateianfang zur Fehlersuche (die erste Zeile ist normalerweise ein Kommentar)
            char hex[3 * 16 + 1] = "";
            for (size_t i = 0; i < len && i < 16; i++) snprintf(hex + 3 * i, 4, "%02X ", (unsigned char)txt[i]);
            ESP_LOGI(TAG, "Dateianfang: %s", hex);
        }
        int lines = 0;
        entries = parse_text(txt, &lines);
        free(txt);
        ESP_LOGI(TAG, "schlaumeier.txt gelesen: %u Bytes, %d Zeilen, %d Eintraege (Anbieter %s, WLAN %s, Key %s)",
                 (unsigned)len, lines, entries, config_provider_name(),
                 g_cfg.wlan_ssid[0] ? "ok" : "FEHLT", config_active_key()[0] ? "ok" : "FEHLT");
        if (g_cfg.wlan_ssid[0] && config_active_key()[0]) {
            nvs_sync(true);
            if (copy_txt) backup_save(copy_txt);
            free(copy_txt);
            goto done;
        }
        free(copy_txt);
    }
    if (entries <= 0) {
        // Datei fehlt oder ist unlesbar (z. B. lauter Nullbytes): ganze Sicherung aus dem Flash zurueck
        char *bak = backup_load();
        if (bak && has_value(bak, "WLAN_SSID") && has_any_key(bak)) {
            char *work = strdup(bak);
            if (work) {
                defaults();
                int n = parse_text(work, NULL);
                free(work);
                bool written = storage_ok() && storage_write_safe("schlaumeier.txt", bak);
                ESP_LOGW(TAG, "schlaumeier.txt %s: %d Einstellungen aus der Sicherung im Flash wiederhergestellt%s",
                         txt ? "unlesbar" : "fehlt", n, written ? ", Datei neu geschrieben" : "");
                free(bak);
                goto done;
            }
        }
        free(bak);
        if (!txt) ESP_LOGW(TAG, "schlaumeier.txt fehlt, nehme gespeicherte Werte");
        else ESP_LOGW(TAG, "schlaumeier.txt unlesbar und keine Sicherung im Flash");
        nvs_sync(false);
    } else {
        // Datei unvollstaendig: fehlende Zugangsdaten aus der Sicherung im Flash nehmen
        config_t keep = g_cfg;
        nvs_sync(false);
        if (keep.wlan_ssid[0]) { memcpy(g_cfg.wlan_ssid, keep.wlan_ssid, sizeof(g_cfg.wlan_ssid)); memcpy(g_cfg.wlan_pass, keep.wlan_pass, sizeof(g_cfg.wlan_pass)); }
        if (keep.openai_key[0]) memcpy(g_cfg.openai_key, keep.openai_key, sizeof(g_cfg.openai_key));
        if (keep.gemini_key[0]) memcpy(g_cfg.gemini_key, keep.gemini_key, sizeof(g_cfg.gemini_key));
        if (keep.mistral_key[0]) memcpy(g_cfg.mistral_key, keep.mistral_key, sizeof(g_cfg.mistral_key));
        memcpy(g_cfg.anbieter, keep.anbieter, sizeof(g_cfg.anbieter));   // Wahl aus der Datei gilt
        memcpy(g_cfg.sprache, keep.sprache, sizeof(g_cfg.sprache));
        ESP_LOGW(TAG, "Zugangsdaten aus dem Flash ergaenzt (WLAN %s, Key %s)", g_cfg.wlan_ssid[0] ? "ok" : "FEHLT", config_active_key()[0] ? "ok" : "FEHLT");
    }
done:
    if (g_cfg.tageslimit < 1) g_cfg.tageslimit = 1;
    if (g_cfg.lautstaerke < 0 || g_cfg.lautstaerke > 100) g_cfg.lautstaerke = 70;
    return g_cfg.wlan_ssid[0] && config_active_key()[0];
}

const char *config_search_mode(void)
{
    // Ein eigener Anbieter hat keine Websuche, da hilft nur der Key eines anderen
    if (config_provider() == PROV_OWN && !g_cfg.openai_key[0] && !g_cfg.mistral_key[0]) return "aus";
    return g_cfg.kinder && !g_cfg.kinder_suche ? "aus" : g_cfg.suche;
}

bool config_photos_allowed(void)
{
    return !g_cfg.kinder || g_cfg.kinder_bilder;
}

provider_t config_provider(void)
{
    if (!strcmp(g_cfg.anbieter, "gemini") || !strcmp(g_cfg.anbieter, "google")) return PROV_GEMINI;
    if (!strcmp(g_cfg.anbieter, "mistral")) return PROV_MISTRAL;
    if (!strcmp(g_cfg.anbieter, "eigen")) return PROV_OWN;
    return PROV_OPENAI;
}

const char *config_provider_name(void)
{
    static const char *const N[] = { "OpenAI", "Gemini", "Mistral" };
    provider_t p = config_provider();
    return p == PROV_OWN ? T("Eigener", "Custom", "Propio", "Personnel", "Personale") : N[p];
}

const char *config_active_key(void)
{
    switch (config_provider()) {
        case PROV_GEMINI: return g_cfg.gemini_key;
        case PROV_MISTRAL: return g_cfg.mistral_key;
        case PROV_OWN: return g_own.url[OWN_CHAT];
        default: return g_cfg.openai_key;
    }
}

// Aendert eine Einstellung dauerhaft in schlaumeier.txt (Flash): ersetzt die
// Zeile "KEY=..." (auch eine auskommentierte "# KEY=...") oder haengt sie an.
static bool secret_key(const char *key)
{
    return strcasestr(key, "KEY") || strcasestr(key, "PASSWORT") || strcasestr(key, "TOKEN") || strcasestr(key, "_URL");
}

static const char *s_last_error = "";
const char *config_last_error(void) { return s_last_error; }

// Aktuelle Einstellungen als Dateiinhalt (falls schlaumeier.txt fehlt oder kaputt ist)
static char *dump_text(void)
{
    const size_t cap = 7168;
    char *t = malloc(cap);
    if (!t) return NULL;
    size_t n = snprintf(t, cap,
        "# Einstellungen fuer den Schlaumeier\n"
        "SPRACHE=%s\nWLAN_SSID=%s\nWLAN_PASSWORT=%s\nANBIETER=%s\nOPENAI_KEY=%s\nGEMINI_KEY=%s\nMISTRAL_KEY=%s\n"
        "GEMINI_STIMME=%s\nGEMINI_MODELL=%s\nMISTRAL_STIMME=%s\nMISTRAL_MODELL=%s\nORT=%s\nORT_LAT=%.4f\nORT_LON=%.4f\n"
        "MODELL=%s\nSTIMME=%s\nZEITZONE=%s\nTAGESLIMIT=%d\nBUDGET_MONAT=%.2f\nLAUTSTAERKE=%d\nMIKRO_DB=%d\n"
        "RUHE_BIS=%d\nSUCHE=%s\nSUCHMODELL=%s\nRUECKFRAGE=%s\nWAKEWORD=%s\nEMPFINDLICHKEIT=%d\nBILDERRAHMEN=%d\n"
        "KINDER=%s\nKINDER_SUCHE=%s\nKINDER_BILDER=%s\n",
        g_cfg.sprache, g_cfg.wlan_ssid, g_cfg.wlan_pass, g_cfg.anbieter, g_cfg.openai_key, g_cfg.gemini_key, g_cfg.mistral_key,
        g_cfg.gemini_stimme, g_cfg.gemini_modell, g_cfg.mistral_stimme, g_cfg.mistral_modell, g_cfg.ort_name, g_cfg.ort_lat, g_cfg.ort_lon,
        g_cfg.modell, g_cfg.stimme, g_cfg.zeitzone, g_cfg.tageslimit, g_cfg.budget_monat, g_cfg.lautstaerke,
        g_cfg.mikro_db, g_cfg.ruhe_bis_stunde, g_cfg.suche, g_cfg.suchmodell, g_cfg.rueckfrage ? "an" : "aus",
        g_cfg.wakeword, g_cfg.empfindlichkeit, g_cfg.bilderrahmen,
        g_cfg.kinder ? "an" : "aus", g_cfg.kinder_suche ? "an" : "aus", g_cfg.kinder_bilder ? "an" : "aus");
    if (n < cap) n += own_dump(t + n, cap - n);
    if (n < cap) n += home_dump(t + n, cap - n);
    if (n < cap && g_cfg.personen[0]) n += snprintf(t + n, cap - n, "PERSONEN=%s\n", g_cfg.personen);
    if (n < cap && g_cfg.haltestellen[0]) n += snprintf(t + n, cap - n, "HALTESTELLEN=%s\n", g_cfg.haltestellen);
    if (n < cap && g_cfg.heim_adresse[0])
        n += snprintf(t + n, cap - n, "HEIM_ADRESSE=%s\nHEIM_LAT=%.5f\nHEIM_LON=%.5f\n", g_cfg.heim_adresse, g_cfg.heim_lat, g_cfg.heim_lon);
    if (n < cap && g_cfg.persoenlichkeit[0]) n += snprintf(t + n, cap - n, "PERSOENLICHKEIT=%s\n", g_cfg.persoenlichkeit);
    for (int i = 0; i < CAL_N && n < cap; i++) {
        if (g_cal.name[i][0]) n += snprintf(t + n, cap - n, "KALENDER%d_NAME=%s\n", i + 1, g_cal.name[i]);
        if (n < cap && g_cal.url[i][0]) n += snprintf(t + n, cap - n, "KALENDER%d_URL=%s\n", i + 1, g_cal.url[i]);
    }
    return t;
}

// Steht in der Datei eine aktive Zeile "KEY=Wert" mit nicht-leerem Wert? (Leerzeichen erlaubt)
static bool has_value(const char *txt, const char *key)
{
    size_t kl = strlen(key);
    for (const char *l = txt; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        const char *p = l;
        if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;   // UTF-8-BOM
        while (*p == ' ' || *p == '\t') p++;
        if (strncasecmp(p, key, kl)) continue;
        p += kl;
        while (*p == ' ' || *p == '\t') p++;
        if (*p++ != '=') continue;
        while (*p == ' ' || *p == '\t') p++;
        if (*p && *p != '\n' && *p != '\r') return true;
    }
    return false;
}

static bool has_any_key(const char *txt)
{
    return has_value(txt, "OPENAI_KEY") || has_value(txt, "GEMINI_KEY") || has_value(txt, "MISTRAL_KEY") || has_value(txt, "EIGEN_URL");
}

// Mehrere Einstellungen auf einmal in schlaumeier.txt schreiben (fehlt die Datei,
// wird sie aus den aktuellen Einstellungen neu angelegt).
bool config_set_many(const char *const *keys, const char *const *vals, int n)
{
    s_last_error = "";
    char *txt = storage_read("schlaumeier.txt", NULL);
    if (!txt || !has_value(txt, "WLAN_SSID") || !has_any_key(txt)) {
        // Datei fehlt oder ist unvollstaendig: Rest eines abgebrochenen Speicherns
        // nehmen, sonst die aktuellen Einstellungen
        char *alt = storage_read("schlaumeier.txt.neu", NULL);
        if (alt && has_value(alt, "WLAN_SSID") && has_any_key(alt)) {
            ESP_LOGW(TAG, "schlaumeier.txt fehlt/unvollstaendig, nehme schlaumeier.txt.neu");
            free(txt); txt = alt;
        } else {
            free(alt);
            // Nur wenn die Datei fehlt oder unlesbar ist; eine gueltige Datei ohne Key
            // (Key nur im Flash) gibt die aktuellen Einstellungen wieder
            char *bak = (!txt || !strchr(txt, '=')) ? backup_load() : NULL;
            if (bak && has_value(bak, "WLAN_SSID") && has_any_key(bak)) {
                ESP_LOGW(TAG, "schlaumeier.txt fehlt/unlesbar, nehme die Sicherung aus dem Flash");
                free(txt); txt = bak; bak = NULL;
            }
            free(bak);
            if (txt && has_value(txt, "WLAN_SSID") && has_any_key(txt)) {
                // schon ersetzt
            } else if (g_cfg.wlan_ssid[0] && (g_cfg.openai_key[0] || g_cfg.gemini_key[0] || g_cfg.mistral_key[0] || g_own.url[OWN_CHAT][0])) {
                ESP_LOGW(TAG, "schlaumeier.txt fehlt/unvollstaendig, lege sie aus den aktuellen Einstellungen neu an");
                free(txt); txt = dump_text();
            } else if (!txt) {
                txt = strdup("# Einstellungen fuer den Schlaumeier\n");
            }
        }
    }
    if (!txt) { s_last_error = T("kein Speicher", "out of memory", "sin memoria", "mémoire insuffisante", "memoria insufficiente"); return false; }
    size_t cap = strlen(txt) + 8;
    for (int i = 0; i < n; i++) cap += strlen(keys[i]) + strlen(vals[i]) + 4;
    char *out = calloc(1, cap);
    bool *done = calloc(n ? n : 1, sizeof(bool));
    if (!out || !done) { free(out); free(done); free(txt); s_last_error = T("kein Speicher", "out of memory", "sin memoria", "mémoire insuffisante", "memoria insufficiente"); return false; }
    char *save = NULL;
    // strtok_r ueberspringt Leerzeilen; das ist hier in Ordnung
    for (char *line = strtok_r(txt, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        const char *p = line;
        bool commented = false;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#') { commented = true; p++; while (*p == ' ') p++; }
        bool replaced = false;
        for (int i = 0; i < n && !replaced; i++) {
            size_t klen = strlen(keys[i]);
            if (done[i] || strncasecmp(p, keys[i], klen)) continue;
            const char *q = p + klen;
            while (*q == ' ' || *q == '\t') q++;
            if (*q != '=') continue;
            // Auskommentierte Zeile nur ersetzen, wenn es keine aktive gibt
            if (commented && strstr(save ? save : "", keys[i])) continue;
            strcat(out, keys[i]); strcat(out, "="); strcat(out, vals[i]); strcat(out, "\n");
            done[i] = replaced = true;
        }
        if (!replaced) { strcat(out, line); strcat(out, "\n"); }
    }
    for (int i = 0; i < n; i++)
        if (!done[i]) { strcat(out, keys[i]); strcat(out, "="); strcat(out, vals[i]); strcat(out, "\n"); }
    // Sicherheitsnetz: nie eine Datei ohne WLAN oder Key zurueckschreiben
    bool ok = false;
    if (has_value(out, "WLAN_SSID") && has_any_key(out)) {
        ok = storage_write_safe("schlaumeier.txt", out);
        if (ok) backup_save(out);
        if (!ok) s_last_error = T("Speichern fehlgeschlagen", "Saving failed", "No se pudo guardar", "Échec de l'enregistrement", "Salvataggio non riuscito");
    } else {
        s_last_error = T("WLAN-Name und ein API-Key müssen gesetzt sein", "Wi-Fi name and an API key are required", "Faltan el nombre de la red wifi y una clave API", "Le nom du Wi-Fi et une clé API sont nécessaires", "Servono il nome della rete Wi-Fi e una chiave API");
        ESP_LOGE(TAG, "Einstellung nicht gespeichert: Datei waere unvollstaendig");
    }
    free(out);
    free(done);
    free(txt);
    for (int i = 0; i < n; i++) {
        if (ok) apply(keys[i], vals[i]);
        // Schluessel und Passwoerter nie ins Log
        ESP_LOGI(TAG, "Einstellung %s=%s %s", keys[i], secret_key(keys[i]) ? "***" : vals[i], ok ? "gespeichert" : "NICHT gespeichert");
    }
    if (ok) nvs_sync(true);   // Zugangsdaten auch im Flash sichern
    return ok;
}

bool config_set(const char *key, const char *val)
{
    return config_set_many(&key, &val, 1);
}
