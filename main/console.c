#include <ctype.h>
// Befehle ueber das USB-Kabel, fuer die Konfigurationsseite tools/schlaumeier.html
// (WebSerial im Browser). Jede Zeile beginnt mit "@SM ", damit Seite und
// Geraet sie zwischen den Log-Zeilen erkennen. Antworten ebenso.
//
//   @SM HELLO                 -> @SM HELLO Schlaumeier <Datum>|<Wake Word>|<Version aus version.txt>
//   @SM QUIET 1|0             -> Log leiser stellen (nur Warnungen) bzw. wieder normal
//   @SM GET                   -> @SM CFG SCHLUESSEL=Wert ... @SM END GET
//   @SM SET SCHLUESSEL=Wert   -> vormerken; @SM SAVE schreibt alle auf einmal
//   @SM STATUS                -> @SM STATUS {json}
//   @SM READ datei            -> @SM DATA <base64> ... @SM END READ <laenge>
//   @SM WRITE datei laenge    -> dann @SM DATA <base64> ..., zuletzt @SM COMMIT
//   @SM DELETE datei          -> Datei loeschen (nur Wake-Word-Dateien, Skills und Bilder)
//   @SM LIST skills|bilder    -> FILE <name> ... END LIST <n>
//   @SM LIST mp3              -> CARD ok|keine|format <MB> <MB frei>, FILE <Groesse> <Pfad base64> ... END LIST <n>
//   @SM UP groesse pfad       -> MP3 auf die SD-Karte, Pfad unter mp3/ in base64. OK UP <Block> <Fenster>,
//                                danach binaer (siehe upload.h), je Block ACK <Bytes>, zuletzt OK UPEND
//   @SM DELMP3 pfad           -> MP3 loeschen, Pfad in base64
//   @SM HATEST                -> Home Assistant erreichbar? OK HATEST <Version>|<Geraete> oder ERR HATEST <Grund> (home.h)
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
// Ein Interrupt weckt die Lese-Task; ist sie langsamer als der Rechner, bremst USB von selbst.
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
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_intr_alloc.h"
#include "esp_rom_crc.h"
#include "soc/interrupts.h"
#include "hal/usb_serial_jtag_ll.h"
#include "mbedtls/base64.h"
#include "own.h"
#include "home.h"
#include "config.h"
#include "models.h"
#include "skills.h"
#include "memory.h"
#include "pics.h"
#include "storage.h"
#include "usage.h"
#include "battery.h"
#include "net.h"
#include "wake.h"
#include "lock.h"
#include "reset.h"
#include "audio.h"
#include "card.h"
#include "mp3.h"
#include "mp3file.h"
#include "realtime.h"
#include "ui.h"
#include "upload.h"
#include "sdkconfig.h"
#include "console.h"

static const char *TAG = "konsole";

#define PREFIX     "@SM "
#define CMD_LINE_MAX   8192
#define CHUNK_B64  3000            // so lang sind die DATA-Zeilen beim Lesen
#define FILE_MAX   (1024 * 1024)
#define LIST_MAX   64              // Dateien pro Ordner bei LIST

static QueueHandle_t s_lines;      // fertige Befehlszeilen (char*, PSRAM)

static void reply(const char *fmt, ...);

// ---- MP3s empfangen (Lese-Task) ---------------------------------------------------
// Diese Task schreibt direkt auf die Karte. Den Flash darf sie nicht anfassen (Stack im PSRAM).
#define UP_TIMEOUT_US 5000000

static upload_t s_up;
static volatile bool s_up_on;      // Bytes gehoeren zu einer Datei, nicht zu Befehlen
static volatile bool s_up_abort;
static const char *s_up_err;       // Fehler: erst den Rest abwarten, dann melden
static int64_t s_up_last;
static int64_t s_up_t0;

static uint32_t up_crc(const uint8_t *d, size_t n) { return esp_rom_crc32_le(0, d, n); }

static void up_feed(const uint8_t *d, size_t n)
{
    s_up_last = esp_timer_get_time();
    while (n && !s_up_err) {
        size_t used;
        up_result_t r = upload_feed(&s_up, d, n, &used);
        d += used;
        n -= used;
        s_up_last = esp_timer_get_time();   // die Karte kann beim Schreiben laenger brauchen
        if (r == UP_ACK) {
            reply("ACK %lu", (unsigned long)s_up.got);
        } else if (r == UP_DONE) {
            bool ok = card_put_end(true);
            uint32_t ms = (esp_timer_get_time() - s_up_t0) / 1000;
            s_up_on = false;
            if (ok) reply("OK UPEND %lu %lu", (unsigned long)s_up.got, (unsigned long)ms);
            else reply("ERR UPEND Karte");
            return;
        } else if (r != UP_MORE) {
            s_up_err = r == UP_CANCEL ? "abgebrochen" : r == UP_CORRUPT ? "kaputt" : "Karte";
        }
    }
}

static void up_check(void)
{
    int64_t idle = esp_timer_get_time() - s_up_last;
    if (s_up_abort && !s_up_err) s_up_err = "abgebrochen";
    if (!s_up_err && idle > UP_TIMEOUT_US) s_up_err = "Zeit";
    // Der Rechner hat evtl. noch Bloecke losgeschickt: warten, bis nichts mehr kommt
    if (!s_up_err || (idle < 300000 && !s_up_abort)) return;
    card_put_end(false);
    const char *e = s_up_err;
    s_up_on = false;
    reply("ERR UPEND %s", e);
}

// ---- Lesen ------------------------------------------------------------------------
static TaskHandle_t s_reader;

static void rx_isr(void *arg)
{
    BaseType_t woken = pdFALSE;
    // Aus, bis die Task den FIFO geleert hat
    usb_serial_jtag_ll_disable_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_OUT_RECV_PKT);
    usb_serial_jtag_ll_clr_intsts_mask(USB_SERIAL_JTAG_INTR_SERIAL_OUT_RECV_PKT);
    vTaskNotifyGiveFromISR(s_reader, &woken);
    portYIELD_FROM_ISR(woken);
}

static void reader_task(void *arg)
{
    char *line = heap_caps_malloc(CMD_LINE_MAX, MALLOC_CAP_SPIRAM);
    int n = 0;
    bool overflow = false;
    uint8_t buf[64];
    for (;;) {
        while (usb_serial_jtag_ll_rxfifo_data_available()) {
            int r = usb_serial_jtag_ll_read_rxfifo(buf, sizeof(buf));
            if (r <= 0) break;
            if (s_up_on) { up_feed(buf, r); continue; }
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
        if (s_up_on) up_check();
        usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_OUT_RECV_PKT);
        // Kam zwischen Leeren und Einschalten etwas, steht der Interrupt noch an und feuert sofort
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
    }
}

void console_start(void)
{
    if (s_lines) return;
    s_lines = xQueueCreate(16, sizeof(char *));
    // Stack im PSRAM: diese Task fasst den Flash nicht an, nur die SD-Karte
    if (xTaskCreatePinnedToCoreWithCaps(reader_task, "konsole", 8192, NULL, 2, &s_reader, tskNO_AFFINITY,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) return;
    // Klappt der Interrupt nicht, liest die Task eben alle 20 ms
    esp_err_t err = esp_intr_alloc(ETS_USB_SERIAL_JTAG_INTR_SOURCE, 0, rx_isr, NULL, NULL);
    if (err != ESP_OK) ESP_LOGW(TAG, "USB-Interrupt: %s", esp_err_to_name(err));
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
    "GEMINI_MODELL", "GEMINI_STIMME", "MISTRAL_MODELL", "MISTRAL_STIMME",
    "EIGEN_URL", "EIGEN_KEY", "EIGEN_MODELL", "EIGEN_STT_URL", "EIGEN_STT_KEY", "EIGEN_STT_MODELL",
    "EIGEN_TTS_URL", "EIGEN_TTS_KEY", "EIGEN_TTS_MODELL", "EIGEN_STIMME", "EIGEN_PREIS", "ORT", "ORT_LAT", "ORT_LON",
    "ZEITZONE", "TAGESLIMIT", "BUDGET_MONAT", "LAUTSTAERKE", "MIKRO_DB", "RUHE_BIS", "PERSOENLICHKEIT",
    "SUCHE", "SUCHMODELL", "RUECKFRAGE", "WAKEWORD", "EMPFINDLICHKEIT", "PERSONEN", "HALTESTELLEN", "HEIM_ADRESSE", "HEIM_LAT", "HEIM_LON", "BILDERRAHMEN",
    "KINDER", "KINDER_SUCHE", "KINDER_BILDER", "HA_URL", "HA_TOKEN",
    "KALENDER1_NAME", "KALENDER1_URL", "KALENDER2_NAME", "KALENDER2_URL", "KALENDER3_NAME", "KALENDER3_URL",
    "KALENDER4_NAME", "KALENDER4_URL", "KALENDER5_NAME", "KALENDER5_URL", NULL
};

static bool known_key(const char *k)
{
    for (int i = 0; KEYS[i]; i++) if (!strcmp(k, KEYS[i])) return true;
    return false;
}

#define PEND_MAX 72
static char *s_pend_k[PEND_MAX], *s_pend_v[PEND_MAX];
static int s_pend_n;

static void pend_clear(void)
{
    for (int i = 0; i < s_pend_n; i++) { free(s_pend_k[i]); free(s_pend_v[i]); }
    s_pend_n = 0;
}

// Eigene Einstellung (leer = automatisch) und was die Modell-Liste gerade vorgibt
static void reply_model(const char *key, const char *val, model_role_t role)
{
    char k[24], v[MODEL_NAME_LEN];
    reply_cfg(key, val);
    snprintf(k, sizeof(k), "%s_AUTO", key);
    model_name_auto(role, v);
    reply_cfg(k, v);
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
    reply_model("MODELL", g_cfg.modell, MODEL_OPENAI_VOICE);
    reply_cfg("STIMME", g_cfg.stimme);
    reply_model("GEMINI_MODELL", g_cfg.gemini_modell, MODEL_GEMINI_VOICE);
    reply_cfg("GEMINI_STIMME", g_cfg.gemini_stimme);
    reply_model("MISTRAL_MODELL", g_cfg.mistral_modell, MODEL_MISTRAL_CHAT);
    reply_cfg("MISTRAL_STIMME", g_cfg.mistral_stimme);
    static const char *const OWN[OWN_N] = { "EIGEN_", "EIGEN_STT_", "EIGEN_TTS_" };
    for (int i = 0; i < OWN_N; i++) {
        char k[24];
        snprintf(k, sizeof(k), "%sURL", OWN[i]); reply_cfg(k, g_own.url[i]);
        snprintf(k, sizeof(k), "%sKEY", OWN[i]); reply_cfg(k, g_own.key[i][0] ? "<gesetzt>" : "");
        snprintf(k, sizeof(k), "%sMODELL", OWN[i]); reply_cfg(k, g_own.model[i]);
    }
    reply_cfg("EIGEN_STIMME", g_own.voice);
    snprintf(v, sizeof(v), "%.4g", g_own.price); reply_cfg("EIGEN_PREIS", g_own.price > 0 ? v : "");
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
    reply_model("SUCHMODELL", g_cfg.suchmodell, MODEL_OPENAI_SEARCH);
    reply_cfg("RUECKFRAGE", g_cfg.rueckfrage ? "an" : "aus");
    reply_cfg("WAKEWORD", g_cfg.wakeword);
    snprintf(v, sizeof(v), "%d", g_cfg.empfindlichkeit); reply_cfg("EMPFINDLICHKEIT", v);
    reply_cfg("PERSONEN", g_cfg.personen);
    reply_cfg("HALTESTELLEN", g_cfg.haltestellen);
    reply_cfg("HEIM_ADRESSE", g_cfg.heim_adresse);
    bool heim = g_cfg.heim_lat || g_cfg.heim_lon;
    snprintf(v, sizeof(v), "%.5f", g_cfg.heim_lat); reply_cfg("HEIM_LAT", heim ? v : "");
    snprintf(v, sizeof(v), "%.5f", g_cfg.heim_lon); reply_cfg("HEIM_LON", heim ? v : "");
    snprintf(v, sizeof(v), "%d", g_cfg.bilderrahmen); reply_cfg("BILDERRAHMEN", v);
    reply_cfg("KINDER", g_cfg.kinder ? "an" : "aus");
    reply_cfg("KINDER_SUCHE", g_cfg.kinder_suche ? "an" : "aus");
    reply_cfg("KINDER_BILDER", g_cfg.kinder_bilder ? "an" : "aus");
    reply_cfg("HA_URL", g_home.url);
    reply_cfg("HA_TOKEN", g_home.token[0] ? "<gesetzt>" : "");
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
          "\"laufzeit_s\":%lld,\"wakeword\":\"%s\",\"eigenes_wakeword\":true,\"skill_kopf\":true,\"termine\":%d,\"kal_stand\":%lld,\"firmware\":\"%s %s\"}",
          u->questions_today, g_cfg.tageslimit, u->cost_today, u->cost_month, g_cfg.budget_monat,
          battery_present() ? battery_percent() : -1, net_wifi_connected() ? "true" : "false",
          storage_ok() ? "true" : "false", storage_free_kb(),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
          (long long)(esp_timer_get_time() / 1000000), wake_word_name(),
          cal_n, (long long)cal_t, __DATE__, __TIME__);
}

static void cmd_home_test(void)
{
    char buf[600];
    if (!net_wifi_connected()) { reply("ERR HATEST wlan"); return; }
    bool ok = home_test(buf, sizeof(buf));
    reply("%s HATEST %s", ok ? "OK" : "ERR", buf);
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

// Antworten nach den alten Anweisungen sollen nicht wiederholt werden
static void skill_changed(void)
{
    skills_plan_reload();
    memory_clear();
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
    if (skills_valid_path(s_w_name)) skill_changed();
    if (ok) reply("OK COMMIT %s %u", s_w_name, (unsigned)s_w_len);
    else reply("ERR COMMIT Speicher");
    write_abort();
}

static void cmd_delete(const char *name)
{
    if (strcmp(name, "wakeword.tflite") && strcmp(name, "wakeword.json") && !skills_valid_path(name) && !pics_valid_path(name)) { reply("ERR DELETE nicht erlaubt"); return; }
    storage_remove(name);
    if (pics_valid_path(name)) pics_reload();
    if (skills_valid_path(name)) skill_changed();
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

// ---- MP3s auf der SD-Karte --------------------------------------------------------
// Zwischen zwei Befehlen bleibt die Karte eingehaengt, das spart bei vielen Dateien Zeit.
#define CARD_IDLE_US 4000000
static bool s_card_held, s_card_dirty, s_up_mode;
static int64_t s_card_used;

bool console_uploading(void) { return s_up_mode; }

static card_state_t hold_card(void)
{
    s_card_used = esp_timer_get_time();
    if (s_card_held) return CARD_OK;
    card_state_t st = card_open();
    s_card_held = st == CARD_OK;
    return st;
}

static void card_tick(void)
{
    if (s_up_on) { s_card_used = esp_timer_get_time(); return; }
    if (!s_card_held || esp_timer_get_time() - s_card_used < CARD_IDLE_US) return;
    if (s_card_dirty) card_scan();
    s_card_dirty = false;
    card_close();
    s_card_held = false;
    if (s_up_mode) {
        s_up_mode = false;
        wake_pause(false);
        audio_tone(TONE_DONE);
        ui_idle();
    }
}

void console_upload_abort(void)
{
    s_up_abort = true;
    while (s_up_on) vTaskDelay(1);
    s_up_abort = false;
    s_card_used = 0;
    if (s_card_held) card_tick();
}

static bool path_arg(const char *b64, char *out, size_t cap)
{
    size_t n = 0;
    if (!b64 || mbedtls_base64_decode((unsigned char *)out, cap - 1, &n, (const unsigned char *)b64, strlen(b64)) != 0) return false;
    out[n] = 0;
    return strlen(out) == n && name_valid_path(out);
}

static void cmd_list_mp3(void)
{
    card_state_t st = hold_card();
    if (st != CARD_OK) {
        reply("CARD %s 0 0", st == CARD_BAD ? "format" : "keine");
        reply("END LIST 0");
        return;
    }
    if (!mp3_active()) { card_scan(); s_card_dirty = false; }
    uint32_t total = 0, free_mb = 0;
    card_space(&total, &free_mb);
    reply("CARD ok %lu %lu", (unsigned long)total, (unsigned long)free_mb);
    char path[256], b64[360];
    card_lock();
    const album_t *all;
    int n = card_albums(&all), sent = 0;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < all[i].n; k++) {
            size_t o = 0;
            int l = snprintf(path, sizeof(path), "%s%s%s", all[i].dir, all[i].dir[0] ? "/" : "", all[i].tracks[k].file);
            if (l >= (int)sizeof(path) || mbedtls_base64_encode((unsigned char *)b64, sizeof(b64), &o, (unsigned char *)path, l) != 0) continue;
            reply("FILE %lu %s", (unsigned long)all[i].tracks[k].size, b64);
            sent++;
        }
    }
    card_unlock();
    s_card_used = esp_timer_get_time();
    reply("END LIST %d", sent);
}

static void cmd_up(char *arg)
{
    char path[256];
    unsigned long len = strtoul(arg, NULL, 10);
    char *sp = strchr(arg, ' ');
    if (!len || !path_arg(sp ? sp + 1 : NULL, path, sizeof(path))) { reply("ERR UP Name"); return; }
    if (rt_active() || !wake_ready()) { reply("ERR UP beschaeftigt"); return; }
    mp3_stop();
    card_state_t st = hold_card();
    if (st != CARD_OK) { reply("ERR UP %s", st == CARD_BAD ? "format" : "keine"); return; }
    if (!s_up.block) s_up.block = heap_caps_malloc(UP_BLOCK, MALLOC_CAP_SPIRAM);
    if (!s_up.block) { reply("ERR UP Speicher"); return; }
    const char *e = card_put_begin(path, len);
    if (e) { reply("ERR UP %s", e); return; }
    if (!s_up_mode) {
        s_up_mode = true;
        wake_pause(true);        // mehr Rechenzeit fuers Schreiben
        ui_upload();
    }
    s_card_dirty = true;
    s_up.crc = up_crc;
    s_up.write = card_put_write;
    upload_begin(&s_up, len);
    s_up_err = NULL;
    s_up_abort = false;
    s_up_t0 = s_up_last = esp_timer_get_time();
    s_up_on = true;
    reply("OK UP %d %d", UP_BLOCK, UP_WINDOW);
}

static void cmd_delete_mp3(const char *arg)
{
    char path[256];
    if (!path_arg(arg, path, sizeof(path))) { reply("ERR DELMP3 Name"); return; }
    mp3_stop();
    card_state_t st = hold_card();
    if (st != CARD_OK) { reply("ERR DELMP3 %s", st == CARD_BAD ? "format" : "keine"); return; }
    s_card_dirty = true;
    if (card_delete(path)) reply("OK DELMP3");
    else reply("ERR DELMP3 Karte");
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
        reply("HELLO Schlaumeier %s %s|%s|%s", __DATE__, __TIME__, wake_word_name(), esp_app_get_description()->version);
    }
    else if (!strcmp(cmd, "LOCK")) reply("OK LOCK %d %d %d", lock_is_set(), lock_is_open(), lock_wait_s());
    else if (!strcmp(cmd, "LOGIN")) cmd_login(arg);
    else if (!strcmp(cmd, "PASSWORT")) cmd_password(arg);
    else if (!strcmp(cmd, "RESET")) {
        reply("OK RESET");
        mp3_stop();
        vTaskDelay(pdMS_TO_TICKS(300));
        factory_reset();
    }
    else if (!strcmp(cmd, "QUIET")) {
        bool q = atoi(arg) != 0;
        esp_log_level_set("*", q ? ESP_LOG_WARN : ESP_LOG_INFO);
        esp_log_level_set("transport_ws", ESP_LOG_NONE);   // gab den API-Key aus
        card_quiet();
        reply("OK QUIET %d", q);
    }
    else if (!strcmp(cmd, "GET")) cmd_get();
    else if (!strcmp(cmd, "SET")) cmd_set(arg);
    else if (!strcmp(cmd, "SAVE")) cmd_save();
    else if (!strcmp(cmd, "STATUS")) cmd_status();
    else if (!strcmp(cmd, "HATEST")) cmd_home_test();
    else if (!strcmp(cmd, "READ")) cmd_read(arg);
    else if (!strcmp(cmd, "WRITE")) cmd_write(arg);
    else if (!strcmp(cmd, "DATA")) cmd_data(arg);
    else if (!strcmp(cmd, "COMMIT")) cmd_commit();
    else if (!strcmp(cmd, "DELETE")) cmd_delete(arg);
    else if (!strcmp(cmd, "LIST") && !strcmp(arg, "mp3")) cmd_list_mp3();
    else if (!strcmp(cmd, "LIST")) cmd_list(arg);
    else if (!strcmp(cmd, "UP")) cmd_up(arg);
    else if (!strcmp(cmd, "DELMP3")) cmd_delete_mp3(arg);
    else if (!strcmp(cmd, "REBOOT")) {
        reply("OK REBOOT");
        mp3_stop();              // merkt sich die Stelle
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
    card_tick();
}
