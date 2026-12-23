#include <ctype.h>
// Befehle ueber das USB-Kabel, fuer die Konfigurationsseite tools/schlaumeier.html
// (WebSerial im Browser). Jede Zeile beginnt mit "@SM ", damit Seite und
// Geraet sie zwischen den Log-Zeilen erkennen. Antworten ebenso.
//
//   @SM HELLO                 -> @SM HELLO Schlaumeier <Datum> <Wake Word>
//   @SM QUIET 1|0             -> Log leiser stellen (nur Warnungen) bzw. wieder normal
//   @SM GET                   -> @SM CFG SCHLUESSEL=Wert ... @SM END GET
//   @SM SET SCHLUESSEL=Wert   -> vormerken; @SM SAVE schreibt alle auf einmal
//   @SM STATUS                -> @SM STATUS {json}
//   @SM READ datei            -> @SM DATA <base64> ... @SM END READ <laenge>
//   @SM WRITE datei laenge    -> dann @SM DATA <base64> ..., zuletzt @SM COMMIT
//   @SM DELETE datei          -> Datei loeschen (nur Wake-Word-Dateien, Skills und Bilder)
//   @SM LIST skills|bilder    -> FILE <name> ... END LIST <n>
//   @SM REBOOT
//   @SM LOCK                  -> @SM OK LOCK <Passwort gesetzt> <offen> <Pause in s>
//   @SM LOGIN passwort        -> OK LOGIN, ERR LOGIN falsch <Pause>, ERR LOGIN warten <Pause>
//   @SM PASSWORT neu          -> setzen, ohne neu: entfernen
//   @SM RESET                 -> Werksreset
//
// Ist ein Passwort gesetzt, gehen vor LOGIN nur HELLO, QUIET, LOCK und REBOOT.
// HELLO (neue Verbindung) sperrt wieder.
//
// Gelesen wird direkt aus dem USB-FIFO (ohne Treiber), damit die Log-Ausgabe
// unveraendert bleibt und ohne angeschlossenen Rechner nichts blockiert.
// Ausgefuehrt werden die Befehle im Hauptprogramm (console_poll), weil dort
// Speicher und NVS sicher benutzt werden koennen.
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include "cal.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "hal/usb_serial_jtag_ll.h"
#include "mbedtls/base64.h"
#include "config.h"
#include "skills.h"
#include "pics.h"
#include "storage.h"
#include "usage.h"
#include "battery.h"
#include "net.h"
#include "wake.h"
#include "lock.h"
#include "reset.h"
#include "sdkconfig.h"
#include "console.h"

static const char *TAG = "konsole";

#define PREFIX     "@SM "
#define CMD_LINE_MAX   8192
#define CHUNK_B64  3000            // so lang sind die DATA-Zeilen beim Lesen
#define FILE_MAX   (1024 * 1024)
#define LIST_MAX   64              // Dateien pro Ordner bei LIST

static QueueHandle_t s_lines;      // fertige Befehlszeilen (char*, PSRAM)

// ---- Lesen ------------------------------------------------------------------------
static void reader_task(void *arg)
{
    char *line = heap_caps_malloc(CMD_LINE_MAX, MALLOC_CAP_SPIRAM);
    int n = 0;
    bool overflow = false;
    uint8_t buf[64];
    for (;;) {
        int got = 0;
        while (usb_serial_jtag_ll_rxfifo_data_available()) {
            int r = usb_serial_jtag_ll_read_rxfifo(buf, sizeof(buf));
            if (r <= 0) break;
            got += r;
            for (int i = 0; i < r; i++) {
                char c = buf[i];
                if (c == '\r') continue;
                if (c == '\n') {
                    if (!overflow && n >= 4 && !memcmp(line, PREFIX, 4)) {
                        char *l = heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
                        if (l) {
                            memcpy(l, line, n);
                            l[n] = 0;
                            if (xQueueSend(s_lines, &l, pdMS_TO_TICKS(2000)) != pdTRUE) free(l);
                        }
                    }
                    n = 0;
                    overflow = false;
                } else if (n < CMD_LINE_MAX - 1) {
                    line[n++] = c;
                } else {
                    overflow = true;
                }
            }
        }
        // Der Rechner schickt nach, sobald der FIFO leer ist; bei Datenfluss schnell weiterlesen
        vTaskDelay(got ? 1 : pdMS_TO_TICKS(20));
    }
}

void console_start(void)
{
    if (s_lines) return;
    s_lines = xQueueCreate(16, sizeof(char *));
    // Stack im PSRAM: diese Task fasst weder Flash noch Dateien an
    xTaskCreatePinnedToCoreWithCaps(reader_task, "konsole", 3072, NULL, 2, NULL, tskNO_AFFINITY,
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

// ---- Ausgabe ----------------------------------------------------------------------
static void reply(const char *fmt, ...)
{
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printf(PREFIX "%s\n", buf);
    fflush(stdout);
}

// Wert ohne Zeilenumbrueche ausgeben
static void reply_cfg(const char *key, const char *val)
{
    // Ganze Zeile auf einmal ausgeben, damit kein Log einer anderen Task hineinrutscht
    char buf[512];
    int n = snprintf(buf, sizeof(buf), PREFIX "CFG %s=", key);
    for (const char *p = val; *p && n < (int)sizeof(buf) - 2; p++) buf[n++] = (*p == '\n' || *p == '\r') ? ' ' : *p;
    buf[n++] = '\n';
    buf[n] = 0;
    fputs(buf, stdout);
    fflush(stdout);
}

// ---- Einstellungen ----------------------------------------------------------------
static const char *const KEYS[] = {
    "SPRACHE", "WLAN_SSID", "WLAN_PASSWORT", "ANBIETER", "OPENAI_KEY", "GEMINI_KEY", "MISTRAL_KEY", "MODELL", "STIMME",
    "GEMINI_MODELL", "GEMINI_STIMME", "MISTRAL_MODELL", "MISTRAL_STIMME", "ORT", "ORT_LAT", "ORT_LON",
    "ZEITZONE", "TAGESLIMIT", "BUDGET_MONAT", "LAUTSTAERKE", "MIKRO_DB", "RUHE_BIS", "PERSOENLICHKEIT",
    "SUCHE", "SUCHMODELL", "RUECKFRAGE", "WAKEWORD", "HALTESTELLEN", "BILDERRAHMEN",
    "KINDER", "KINDER_SUCHE", "KINDER_BILDER",
    "KALENDER1_NAME", "KALENDER1_URL", "KALENDER2_NAME", "KALENDER2_URL", "KALENDER3_NAME", "KALENDER3_URL",
    "KALENDER4_NAME", "KALENDER4_URL", "KALENDER5_NAME", "KALENDER5_URL", NULL
};

static bool known_key(const char *k)
{
    for (int i = 0; KEYS[i]; i++) if (!strcmp(k, KEYS[i])) return true;
    return false;
}

#define PEND_MAX 48
static char *s_pend_k[PEND_MAX], *s_pend_v[PEND_MAX];
static int s_pend_n;

static void pend_clear(void)
{
    for (int i = 0; i < s_pend_n; i++) { free(s_pend_k[i]); free(s_pend_v[i]); }
    s_pend_n = 0;
}

static void cmd_get(void)
{
    char v[48];
    reply_cfg("WLAN_SSID", g_cfg.wlan_ssid);
    // Geheimes nie zuruecksenden, nur ob es gesetzt ist
    reply_cfg("WLAN_PASSWORT", g_cfg.wlan_pass[0] ? "<gesetzt>" : "");
    reply_cfg("SPRACHE", g_cfg.sprache);
    reply_cfg("ANBIETER", g_cfg.anbieter);
    reply_cfg("OPENAI_KEY", g_cfg.openai_key[0] ? "<gesetzt>" : "");
    reply_cfg("GEMINI_KEY", g_cfg.gemini_key[0] ? "<gesetzt>" : "");
    reply_cfg("MISTRAL_KEY", g_cfg.mistral_key[0] ? "<gesetzt>" : "");
    reply_cfg("MODELL", g_cfg.modell);
    reply_cfg("STIMME", g_cfg.stimme);
    reply_cfg("GEMINI_MODELL", g_cfg.gemini_modell);
    reply_cfg("GEMINI_STIMME", g_cfg.gemini_stimme);
    reply_cfg("MISTRAL_MODELL", g_cfg.mistral_modell);
    reply_cfg("MISTRAL_STIMME", g_cfg.mistral_stimme);
    reply_cfg("ORT", g_cfg.ort_name);
    snprintf(v, sizeof(v), "%.4f", g_cfg.ort_lat); reply_cfg("ORT_LAT", v);
    snprintf(v, sizeof(v), "%.4f", g_cfg.ort_lon); reply_cfg("ORT_LON", v);
    reply_cfg("ZEITZONE", g_cfg.zeitzone);
    snprintf(v, sizeof(v), "%d", g_cfg.tageslimit); reply_cfg("TAGESLIMIT", v);
    snprintf(v, sizeof(v), "%.2f", g_cfg.budget_monat); reply_cfg("BUDGET_MONAT", v);
    snprintf(v, sizeof(v), "%d", g_cfg.lautstaerke); reply_cfg("LAUTSTAERKE", v);
    snprintf(v, sizeof(v), "%d", g_cfg.mikro_db); reply_cfg("MIKRO_DB", v);
    snprintf(v, sizeof(v), "%d", g_cfg.ruhe_bis_stunde); reply_cfg("RUHE_BIS", v);
    reply_cfg("PERSOENLICHKEIT", g_cfg.persoenlichkeit);
    reply_cfg("SUCHE", g_cfg.suche);
    reply_cfg("SUCHMODELL", g_cfg.suchmodell);
    reply_cfg("RUECKFRAGE", g_cfg.rueckfrage ? "an" : "aus");
    reply_cfg("WAKEWORD", g_cfg.wakeword);
    reply_cfg("HALTESTELLEN", g_cfg.haltestellen);
    snprintf(v, sizeof(v), "%d", g_cfg.bilderrahmen); reply_cfg("BILDERRAHMEN", v);
    reply_cfg("KINDER", g_cfg.kinder ? "an" : "aus");
    reply_cfg("KINDER_SUCHE", g_cfg.kinder_suche ? "an" : "aus");
    reply_cfg("KINDER_BILDER", g_cfg.kinder_bilder ? "an" : "aus");
    for (int i = 0; i < CAL_N; i++) {
        char k[24];
        snprintf(k, sizeof(k), "KALENDER%d_NAME", i + 1); reply_cfg(k, g_cal.name[i]);
        // Kalenderadressen enthalten oft einen geheimen Schluessel: nie zuruecksenden
        snprintf(k, sizeof(k), "KALENDER%d_URL", i + 1); reply_cfg(k, g_cal.url[i][0] ? "<gesetzt>" : "");
    }
    reply("END GET");
}

static void cmd_set(char *arg)
{
    char *eq = strchr(arg, '=');
    if (!eq) { reply("ERR SET ohne ="); return; }
    *eq = 0;
    if (!known_key(arg)) { reply("ERR SET unbekannt %s", arg); return; }
    if (s_pend_n >= PEND_MAX) { reply("ERR SET zu viele"); return; }
    s_pend_k[s_pend_n] = strdup(arg);
    s_pend_v[s_pend_n] = strdup(eq + 1);
    s_pend_n++;
    reply("OK SET %s", arg);
}

static void cmd_save(void)
{
    if (!s_pend_n) { reply("OK SAVE 0"); return; }
    bool ok = config_set_many((const char *const *)s_pend_k, (const char *const *)s_pend_v, s_pend_n);
    int n = s_pend_n;
    pend_clear();
    if (ok) reply("OK SAVE %d", n);
    else reply("ERR SAVE %s", config_last_error()[0] ? config_last_error() : "unbekannter Fehler");
}

static void cmd_status(void)
{
    const usage_t *u = usage_get();
    int cal_n = 0;
    time_t cal_t = 0;
    cal_status(&cal_n, &cal_t);
    reply("STATUS {\"fragen_heute\":%d,\"tageslimit\":%d,\"kosten_heute\":%.4f,\"kosten_monat\":%.3f,"
          "\"budget\":%.2f,\"akku\":%d,\"wlan\":%s,\"sd\":%s,\"speicher_frei\":%d,\"ram_intern\":%u,\"ram_psram\":%u,"
          "\"laufzeit_s\":%lld,\"wakeword\":\"%s\",\"eigenes_wakeword\":%s,\"termine\":%d,\"kal_stand\":%lld,\"firmware\":\"%s %s\"}",
          u->questions_today, g_cfg.tageslimit, u->cost_today, u->cost_month, g_cfg.budget_monat,
          battery_present() ? battery_percent() : -1, net_wifi_connected() ? "true" : "false",
          storage_ok() ? "true" : "false", storage_free_kb(),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
          (long long)(esp_timer_get_time() / 1000000), wake_word_name(),
#if CONFIG_SCHLAUMEIER_EIGENES_WAKEWORD
          "true",
#else
          "false",
#endif
          cal_n, (long long)cal_t, __DATE__, __TIME__);
}

// ---- Dateien ----------------------------------------------------------------------
static bool readable(const char *n)
{
    static const char *const R[] = { "gedaechtnis.txt", "liste.txt", "todo.txt", "erinnerungen.txt", "verlauf.txt", "wakeword.json", NULL };
    for (int i = 0; R[i]; i++) if (!strcmp(n, R[i])) return true;
    return skills_valid_path(n) || pics_valid_path(n);
}

static bool writable(const char *n)
{
    static const char *const W[] = { "gedaechtnis.txt", "liste.txt", "todo.txt", "wakeword.tflite", "wakeword.json", NULL };
    for (int i = 0; W[i]; i++) if (!strcmp(n, W[i])) return true;
    return skills_valid_path(n) || pics_valid_path(n);
}

static void cmd_read(const char *name)
{
    if (!readable(name)) { reply("ERR READ nicht erlaubt"); return; }
    size_t len = 0;
    char *data = storage_read(name, &len);
    if (!data) len = 0;   // fehlt: leer
    char *b64 = heap_caps_malloc(CHUNK_B64 + 8, MALLOC_CAP_SPIRAM);
    size_t raw = CHUNK_B64 / 4 * 3;
    for (size_t off = 0; b64 && off < len; off += raw) {
        size_t n = len - off < raw ? len - off : raw, o = 0;
        mbedtls_base64_encode((unsigned char *)b64, CHUNK_B64 + 8, &o, (unsigned char *)data + off, n);
        b64[o] = 0;
        printf(PREFIX "DATA %s\n", b64);
    }
    fflush(stdout);
    free(b64);
    free(data);
    reply("END READ %u", (unsigned)len);
}

static char s_w_name[48];
static uint8_t *s_w_buf;
static size_t s_w_len, s_w_got;

static void write_abort(void)
{
    free(s_w_buf);
    s_w_buf = NULL;
    s_w_name[0] = 0;
}

static void cmd_write(char *arg)
{
    char name[48];
    unsigned len = 0;
    if (sscanf(arg, "%47s %u", name, &len) != 2 || !writable(name)) { reply("ERR WRITE nicht erlaubt"); return; }
    if (pics_valid_path(name)) {
        if (!pics_valid_size(len)) { reply("ERR WRITE falsche Bildgroesse"); return; }
        if (!storage_exists(name) && (pics_count() >= PIC_MAX || storage_free_kb() < PIC_RESERVE_KB)) { reply("ERR WRITE voll"); return; }
    }
    if (len > FILE_MAX) { reply("ERR WRITE zu gross"); return; }
    write_abort();
    s_w_buf = heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM);
    if (!s_w_buf) { reply("ERR WRITE kein Speicher"); return; }
    snprintf(s_w_name, sizeof(s_w_name), "%s", name);
    s_w_len = len;
    s_w_got = 0;
    reply("OK WRITE %s", name);
}

static void cmd_data(const char *b64)
{
    if (!s_w_buf) { reply("ERR DATA ohne WRITE"); return; }
    size_t o = 0;
    if (mbedtls_base64_decode(s_w_buf + s_w_got, s_w_len - s_w_got + 1, &o,
                              (const unsigned char *)b64, strlen(b64)) != 0) {
        write_abort();
        reply("ERR DATA kaputt");
        return;
    }
    s_w_got += o;
    reply("OK DATA %u", (unsigned)s_w_got);
}

static void cmd_commit(void)
{
    if (!s_w_buf) { reply("ERR COMMIT ohne WRITE"); return; }
    if (s_w_got != s_w_len) { write_abort(); reply("ERR COMMIT unvollstaendig"); return; }
    bool ok = storage_write_bin(s_w_name, s_w_buf, s_w_len);
    ESP_LOGI(TAG, "%s (%u Bytes) %s", s_w_name, (unsigned)s_w_len, ok ? "gespeichert" : "NICHT gespeichert");
    if (pics_valid_path(s_w_name)) {
        if (!ok) storage_remove(s_w_name);   // kein halbes Bild liegen lassen
        pics_reload();
    }
    if (ok) reply("OK COMMIT %s %u", s_w_name, (unsigned)s_w_len);
    else reply("ERR COMMIT Speicher");
    write_abort();
}

static void cmd_delete(const char *name)
{
    if (strcmp(name, "wakeword.tflite") && strcmp(name, "wakeword.json") && !skills_valid_path(name) && !pics_valid_path(name)) { reply("ERR DELETE nicht erlaubt"); return; }
    storage_remove(name);
    if (pics_valid_path(name)) pics_reload();
    reply("OK DELETE %s", name);
}

// Dateien eines erlaubten Ordners auflisten (Skills und eigene Bilder)
static void cmd_list(const char *dir)
{
    if (strcmp(dir, SKILL_DIR) && strcmp(dir, PIC_DIR)) { reply("ERR LIST nicht erlaubt"); return; }
    char (*names)[40] = heap_caps_calloc(LIST_MAX, 40, MALLOC_CAP_SPIRAM);
    int n = names ? storage_list(dir, names, LIST_MAX) : 0;
    for (int i = 0; i < n; i++) {
        for (char *c = names[i]; *c; c++) *c = tolower((unsigned char)*c);   // FAT liefert evtl. Grossbuchstaben
        reply("FILE %s", names[i]);
    }
    free(names);
    reply("END LIST %d", n);
}

// ---- Passwort ---------------------------------------------------------------------
static void cmd_login(const char *pw)
{
    int wait = lock_wait_s();
    if (wait) { reply("ERR LOGIN warten %d", wait); return; }
    if (lock_try(pw)) reply("OK LOGIN");
    else reply("ERR LOGIN falsch %d", lock_wait_s());
}

static void cmd_password(const char *pw)
{
    size_t n = strlen(pw);
    if (n && (n < LOCK_PW_MIN || n > LOCK_PW_MAX)) { reply("ERR PASSWORT Laenge"); return; }
    if (lock_set(pw)) reply("OK PASSWORT %d", lock_is_set());
    else reply("ERR PASSWORT Speicher");
}

static bool needs_login(const char *cmd)
{
    static const char *const FREE[] = { "HELLO", "QUIET", "LOCK", "LOGIN", "REBOOT", NULL };
    if (lock_is_open()) return false;
    for (int i = 0; FREE[i]; i++) if (!strcmp(cmd, FREE[i])) return false;
    return true;
}

// ---- Ausfuehren -------------------------------------------------------------------
static void execute(char *l)
{
    char *cmd = l + 4, *arg = strchr(cmd, ' ');
    if (arg) *arg++ = 0;
    else arg = "";
    if (needs_login(cmd)) reply("ERR %s gesperrt", cmd);
    else if (!strcmp(cmd, "HELLO")) {
        lock_close();
        pend_clear();
        write_abort();
        reply("HELLO Schlaumeier %s %s|%s", __DATE__, __TIME__, wake_word_name());
    }
    else if (!strcmp(cmd, "LOCK")) reply("OK LOCK %d %d %d", lock_is_set(), lock_is_open(), lock_wait_s());
    else if (!strcmp(cmd, "LOGIN")) cmd_login(arg);
    else if (!strcmp(cmd, "PASSWORT")) cmd_password(arg);
    else if (!strcmp(cmd, "RESET")) {
        reply("OK RESET");
        vTaskDelay(pdMS_TO_TICKS(300));
        factory_reset();
    }
    else if (!strcmp(cmd, "QUIET")) {
        bool q = atoi(arg) != 0;
        esp_log_level_set("*", q ? ESP_LOG_WARN : ESP_LOG_INFO);
        esp_log_level_set("transport_ws", ESP_LOG_NONE);   // gab den API-Key aus
        reply("OK QUIET %d", q);
    }
    else if (!strcmp(cmd, "GET")) cmd_get();
    else if (!strcmp(cmd, "SET")) cmd_set(arg);
    else if (!strcmp(cmd, "SAVE")) cmd_save();
    else if (!strcmp(cmd, "STATUS")) cmd_status();
    else if (!strcmp(cmd, "READ")) cmd_read(arg);
    else if (!strcmp(cmd, "WRITE")) cmd_write(arg);
    else if (!strcmp(cmd, "DATA")) cmd_data(arg);
    else if (!strcmp(cmd, "COMMIT")) cmd_commit();
    else if (!strcmp(cmd, "DELETE")) cmd_delete(arg);
    else if (!strcmp(cmd, "LIST")) cmd_list(arg);
    else if (!strcmp(cmd, "REBOOT")) {
        reply("OK REBOOT");
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
    }
    else reply("ERR unbekannt %s", cmd);
}

void console_poll(void)
{
    if (!s_lines) return;
    char *l;
    while (xQueueReceive(s_lines, &l, 0) == pdTRUE) {
        execute(l);
        free(l);
    }
}
