// Schlaumeier - Sprachassistent auf dem Waveshare ESP32-S3-ePaper-1.54 V2
// Wake Word -> OpenAI Realtime (gpt-realtime-2.1-mini) -> Lautsprecher + E-Paper
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "nvs_flash.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/i2c_master.h"
#include "board.h"
#include "epd.h"
#include "ui.h"
#include "storage.h"
#include "config.h"
#include "lang.h"
#include "skills.h"
#include "cal.h"
#include "models.h"
#include "update.h"
#include "pics.h"
#include "net.h"
#include "audio.h"
#include "wake.h"
#include "realtime.h"
#include "usage.h"
#include "memory.h"
#include "tools.h"
#include "shortcut.h"
#include "battery.h"
#include "console.h"
#include "lock.h"
#include "reset.h"
#include "mp3.h"

static const char *TAG = "main";

typedef enum { EV_WAKE, EV_RT } ev_kind_t;
typedef struct { ev_kind_t kind; rt_state_t st; char info[96]; } ev_t;
static QueueHandle_t s_ev;
static EXT_RAM_BSS_ATTR char s_why[200];   // letzte Fehlermeldung, fuer ev_t.info oft zu lang
static time_t s_hold_until = 0;   // bis dahin bleibt die letzte Anzeige stehen
static void browse_end(void);

static void on_wake(void)
{
    ev_t e = { .kind = EV_WAKE };
    xQueueSend(s_ev, &e, 0);
}

static void on_rt_state(rt_state_t st, const char *info)
{
    ev_t e = { .kind = EV_RT, .st = st };
    if (st == RT_FAILED) snprintf(s_why, sizeof(s_why), "%s", info ? info : "");
    else if (info) snprintf(e.info, sizeof(e.info), "%s", info);
    xQueueSend(s_ev, &e, pdMS_TO_TICKS(100));
}

// Der Spieler hat aufgehoert und statt der Uhr eine Meldung gezeigt: die bleibt kurz stehen
static void mp3_hold(void)
{
    if (!mp3_active()) s_hold_until = ui_is_idle() ? 0 : time(NULL) + 15;
}

// Kurzbefehl "Bildergalerie": alle eigenen Bilder nacheinander, kurzer Tastendruck blaettert weiter
#define GALLERY_S      600
#define GALLERY_STEP_S 15
static time_t s_gallery_next;          // 0 = keine Galerie

static void gallery_set(bool on) { s_gallery_next = on ? time(NULL) + GALLERY_STEP_S : 0; }

static void gallery_step(void)
{
    if (!pics_show_next()) { s_hold_until = 0; gallery_set(false); }
    else gallery_set(true);
}

// Ein Skill mit "Zeit:" ist dran. Laeuft gerade etwas anderes, versucht es der naechste Tick
static void start_planned(time_t now)
{
    char id[SKILL_ID_MAX + 1], name[64];
    if (!skills_due(now, id, name)) return;
    if (rt_active() || mp3_active() || console_uploading() || tools_quiet_active() || tools_alarm_active() || !net_wifi_connected()) return;
    skills_due_done(id);
    if (usage_limit_reached()) { ESP_LOGW(TAG, "Skill %s faellt aus: Tageslimit oder Budget erreicht", id); return; }
    ESP_LOGI(TAG, "Skill %s startet von selbst", id);
    browse_end();
    gallery_set(false);
    ui_widget_release();
    audio_tone(TONE_WAKE);
    ui_face(FACE_THINKING, name);
    models_pause();
    cal_pause();
    if (!rt_start_skill(id, name)) ESP_LOGW(TAG, "keine Verbindung fuer Skill %s", id);
}

static void start_session(void)
{
    if (rt_active()) return;
    if (mp3_playing() || console_uploading()) return;   // dann hoert er nicht zu
    browse_end();
    gallery_set(false);
    if (tools_quiet_active()) return;
    if (tools_alarm_active()) { tools_alarm_dismiss(); return; }
    if (usage_limit_reached()) {
        ui_limit();
        audio_tone(TONE_LIMIT);
        s_hold_until = time(NULL) + 20;
        return;
    }
    if (!net_wifi_connected()) {
        ui_error(T("Kein WLAN. Ich versuche es weiter.", "No Wi-Fi. I’ll keep trying.", "Sin wifi. Sigo intentándolo.", "Pas de Wi-Fi. Je réessaie.", "Niente Wi-Fi. Continuo a provare."));
        audio_tone(TONE_ERROR);
        s_hold_until = time(NULL) + 15;
        return;
    }
    audio_tone(TONE_WAKE);
    ui_face(FACE_LISTENING, LISTEN_TXT);
    models_pause();
    cal_pause();   // Kalender laedt gerade? abbrechen, damit die Verbindung Speicher hat
    if (!rt_start()) {
        ui_error(T("Konnte keine Verbindung aufbauen.", "Couldn’t connect.", "No pude conectarme.", "Connexion impossible.", "Non riesco a collegarmi."));
        audio_tone(TONE_ERROR);
        s_hold_until = time(NULL) + 15;
    }
}

static void handle_rt(const ev_t *e)
{
    switch (e->st) {
        case RT_CONNECTING:
            break;
        case RT_LISTENING:
            ui_widget_release();
            ui_face(FACE_LISTENING, LISTEN_TXT);
            break;
        case RT_THINKING:
            ui_face(FACE_THINKING, T("Moment…", "One moment…", "Un momento…", "Un instant…", "Un attimo…"));
            break;
        case RT_SPEAKING:
            if (!rt_widget_this_turn()) ui_face(FACE_SPEAKING, NULL);
            break;
        case RT_FOLLOWUP:
            if (e->info[0] && !rt_widget_this_turn() && rt_last_answer()[0]) ui_answer(rt_last_answer(), true);
            break;
        case RT_ENDED:
            usage_save();
            shortcut_t sc = shortcut_take();
            if (sc) {
                if (mp3_after_session(false)) mp3_hold();
                int hold = shortcut_run(sc);
                gallery_set(sc == SC_GALLERY && !hold);
                s_hold_until = time(NULL) + (hold ? hold : GALLERY_S);
            } else if (tools_quiet_active()) {
                mp3_after_session(true);
                mp3_stop();
                wake_set_listening(false);
                ui_quiet(tools_quiet_until_hour());
            } else if (mp3_after_session(rt_user_ended())) {
                s_hold_until = 0;
                mp3_hold();
            } else if (rt_user_ended()) {
                // Per Taste oder "Danke" beendet: direkt zum Startbildschirm
                tools_timer_hide();
                s_hold_until = 0;
                if (mp3_active()) mp3_show();
                else ui_idle();
            } else {
                // Antwort oder Anzeige noch eine Weile stehen lassen
                if (!rt_widget_this_turn() && rt_last_answer()[0]) ui_answer(rt_last_answer(), false);
                int hold = rt_widget_this_turn() ? 120 : 45;
                // lange Antworten: so lange, dass jede Seite zweimal zu sehen ist
                int pages_hold = ui_answer_pages() * 2 * 10;
                if (pages_hold > hold) hold = pages_hold;
                s_hold_until = time(NULL) + hold;
                if (!rt_last_answer()[0] && !rt_widget_this_turn()) s_hold_until = 0;
            }
            break;
        case RT_FAILED:
            usage_save();
            mp3_after_session(true);
            ui_error(s_why[0] ? s_why : T("Die Verbindung ist fehlgeschlagen.", "The connection failed.", "La conexión ha fallado.", "La connexion a échoué.", "La connessione non è riuscita."));
            audio_tone(TONE_ERROR);
            s_hold_until = time(NULL) + 20;
            break;
    }
}

// Verlauf: obere Taste kurz hinter den Seiten des Startbildschirms zeigt die letzte Anzeige,
// jeder weitere kurze Druck die naechstaeltere (bei Antworten erst deren Seiten).
// Abfahrtstafeln werden dafuer frisch geladen (ohne OpenAI, kostet nichts).
static int s_browse = -1;          // gezeigter Eintrag im Verlauf, -1 = nicht beim Blaettern

static void browse_end(void)
{
    s_browse = -1;
    ui_history_freeze(false);
}

static bool browse_show(int i)
{
    ui_replay_t kind = ui_history_kind(i);
    if (kind == REPLAY_NONE) return false;
    audio_tone(TONE_CLICK);
    ui_history_freeze(true);       // Zurueckblaettern veraendert den Verlauf nicht
    s_browse = i;
    if (kind == REPLAY_DEPARTURES) {
        const char *stop, *line;
        ui_history_query(i, &stop, &line);
        char st[64], ln[16];       // Kopie: das Neuladen schreibt den Verlauf nicht, aber sicher ist sicher
        snprintf(st, sizeof(st), "%s", stop);
        snprintf(ln, sizeof(ln), "%s", line);
        tools_replay_departures(st, ln);
    } else {
        ui_history_show(i);
    }
    int hold = kind == REPLAY_DEPARTURES ? 120 : 60;
    int pages_hold = ui_answer_pages() * 2 * 10;   // jede Seite zweimal
    if (pages_hold > hold) hold = pages_hold;
    s_hold_until = time(NULL) + hold;
    return true;
}

static i2c_master_bus_handle_t i2c_init(void)
{
    i2c_master_bus_config_t c = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&c, &bus));
    // Haengt ein Chip noch mitten in einer Uebertragung (z. B. nach Tiefschlaf
    // oder Reset), gibt dieser Reset den Bus mit 9 Takten wieder frei.
    i2c_master_bus_reset(bus);
    return bus;
}

// Power-Taste gehalten: "Gute Nacht" zeigen und ausschalten. Im Akkubetrieb geht der
// Strom aus; haengt er am USB, schlaeft der Chip tief, bis eine Taste ihn weckt.
static void power_off(void)
{
    ESP_LOGI(TAG, "Ausschalten");
    update_keep();         // sonst haelt der Bootloader das fuer einen Absturz
    if (rt_active()) rt_stop();
    console_upload_abort();
    mp3_stop();            // merkt sich die Stelle
    audio_stop();
    audio_tone(TONE_BYE);
    usage_save();
    ui_sleep();
    ui_history_flush();
    storage_unmount();     // nichts darf mehr halb geschrieben sein, wenn der Strom weg ist
    ui_wait_shown(6000);
    epd_sleep();
    while (gpio_get_level(PIN_BTN_PWR) == 0) vTaskDelay(pdMS_TO_TICKS(20));   // erst loslassen
    vTaskDelay(pdMS_TO_TICKS(200));
    gpio_set_level(PIN_VBAT_PWR, 0);          // Akku-Selbsthaltung loesen
    vTaskDelay(pdMS_TO_TICKS(300));
    // Noch Strom da (USB): Tiefschlaf, Wecken mit Power- oder oberer Taste
    esp_sleep_enable_ext1_wakeup_io((1ULL << PIN_BTN_PWR) | (1ULL << PIN_BTN_BOOT), ESP_EXT1_WAKEUP_ANY_LOW);
    esp_deep_sleep_start();
}

// Ruhezustand, einmal pro Minute: Uhr und eigene Bilder wechseln sich ab, je
// BILDERRAHMEN Minuten. Laeuft ein Timer, bleibt die Uhr stehen, sie zeigt den Rest.
static void idle_show(int idle_min)
{
    int len = g_cfg.bilderrahmen;
    bool picture = len > 0 && pics_count() > 0 && tools_timer_left() <= 0 && (idle_min / len) % 2 == 1;
    if (!picture) ui_idle();
    else if ((idle_min % len == 0 || !ui_frame_active()) && !pics_show_next()) ui_idle();
}

// Beide Tasten gehalten: Werksreset nach RESET_HOLD_S Sekunden, mit Countdown auf dem Display.
// Kehrt zurueck, sobald beide wieder los sind. 0 = nicht gedrueckt, 1 = nur kurz, 2 = Countdown war zu sehen.
static bool both_pressed(void) { return !gpio_get_level(PIN_BTN_BOOT) && !gpio_get_level(PIN_BTN_PWR); }

static int reset_combo(void)
{
    if (!both_pressed()) return 0;
    int64_t start = esp_timer_get_time();
    int shown = 0;
    while (both_pressed()) {
        int s = (int)((esp_timer_get_time() - start) / 1000000);
        if (s >= RESET_HOLD_S) factory_reset();   // kehrt nicht zurueck
        if (s > shown) {
            if (!shown && rt_active()) rt_stop();
            if (!shown) { console_upload_abort(); mp3_pause(); }
            shown = s;
            ui_reset_countdown(RESET_HOLD_S - s);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    while (!gpio_get_level(PIN_BTN_BOOT) || !gpio_get_level(PIN_BTN_PWR)) vTaskDelay(pdMS_TO_TICKS(20));
    return shown ? 2 : 1;
}

// Neue Firmware installieren. Kehrt nur zurueck, wenn es nicht geklappt hat.
static void run_update(void)
{
    const char *why;
    if (battery_present() && battery_percent() < 25)
        why = T("Der Akku ist zu leer. Steck mich an und versuch es später noch einmal.", "My battery is too low. Plug me in and try again later.", "Tengo poca batería. Enchúfame e inténtalo más tarde.", "Ma batterie est trop faible. Branche-moi et réessaie plus tard.", "Ho poca batteria. Collegami e riprova più tardi.");
    else if (tools_timer_left() > 0)
        why = T("Gerade läuft ein Timer. Versuch es danach noch einmal.", "A timer is running. Try again afterwards.", "Hay un temporizador en marcha. Inténtalo después.", "Un minuteur est en cours. Réessaie après.", "C’è un timer attivo. Riprova dopo.");
    else if (!net_wifi_connected())
        why = T("Kein WLAN. Ich versuche es weiter.", "No Wi-Fi. I’ll keep trying.", "Sin wifi. Sigo intentándolo.", "Pas de Wi-Fi. Je réessaie.", "Niente Wi-Fi. Continuo a provare.");
    else {
        audio_tone(TONE_DONE);
        mp3_stop();
        models_pause();
        cal_pause();
        usage_save();
        ui_history_flush();
        wake_pause(true);      // das Schreiben in den Flash haelt alles andere immer wieder an
        why = update_install();
        wake_pause(false);
    }
    ui_error(why);
    audio_tone(TONE_ERROR);
    s_hold_until = time(NULL) + 30;
}

static void halt(const char *msg)
{
    update_back();             // liegt es an einer neuen Firmware? Dann startet wieder die alte
    ESP_LOGE(TAG, "Angehalten: %s", msg);
    ui_error(msg);
    // Ueber USB laesst sich das Geraet trotzdem einrichten (tools/schlaumeier.html)
    for (;;) {
        console_poll();
        if (reset_combo() == 2) ui_error(msg);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Start (Grund: %d, Weckquelle: %d)", (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause());
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    // Selbsthaltung, damit das Geraet im Akkubetrieb an bleibt
    gpio_config_t hold = { .pin_bit_mask = 1ULL << PIN_VBAT_PWR, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&hold);
    gpio_set_level(PIN_VBAT_PWR, 1);
    gpio_config_t btn = { .pin_bit_mask = (1ULL << PIN_BTN_BOOT) | (1ULL << PIN_BTN_PWR), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&btn);

    s_ev = xQueueCreate(16, sizeof(ev_t));
    i2c_master_bus_handle_t bus = i2c_init();

    ui_init();
    epd_init();
    ui_boot(T("Starte…", "Starting…", "Arrancando…", "Démarrage…", "Avvio…"));

    update_init();
    storage_init();
    factory_reset_resume();
    lock_init();
    ESP_LOGI(TAG, "Start: Einstellungen");
    bool cfg_ok = config_load();
    skills_init();     // beim ersten Start Beispielskill anlegen
    skills_plan_reload();
    pics_reload();     // Namen der eigenen Bilder
    mp3_init();        // MP3s auf der SD-Karte, falls eine steckt
    models_init();     // Namen und Preise der KI-Modelle
    cal_init();        // Termine aus dem Zwischenspeicher
    console_start();   // Konfigurationsseite ueber USB, auch ohne gueltige Einstellungen
    if (!cfg_ok) {
        halt(T("Mir fehlen WLAN oder API-Key. Richte mich per USB mit schlaumeier.html ein.",
           "I’m missing Wi-Fi or the API key. Set me up over USB with schlaumeier.html.",
           "Me faltan la wifi o la clave API. Configúrame por USB con schlaumeier.html.",
           "Il me manque le Wi-Fi ou la clé API. Configure-moi par USB avec schlaumeier.html.",
           "Mi mancano il Wi-Fi o la chiave API. Configurami via USB con schlaumeier.html."));
    }
    ESP_LOGI(TAG, "Start: Verbrauch und Verlauf");
    usage_init();
    memory_init();
    ui_history_load();
    ESP_LOGI(TAG, "Start: Uhr-Chip");
    rtc_clock_init(bus);
    setenv("TZ", g_cfg.zeitzone, 1);
    tzset();
    rtc_clock_load();

    ESP_LOGI(TAG, "Start: Audio");
    if (!audio_init(bus)) halt(T("Audio-Chip antwortet nicht.", "The audio chip doesn’t respond.", "El chip de audio no responde.", "La puce audio ne répond pas.", "Il chip audio non risponde."));
    audio_set_volume(g_cfg.lautstaerke);
    battery_init();

    ui_boot(T("Verbinde mit dem WLAN…", "Connecting to Wi-Fi…", "Conectando a la wifi…", "Connexion au Wi-Fi…", "Connessione al Wi-Fi…"));
    if (!net_wifi_start(g_cfg.wlan_ssid, g_cfg.wlan_pass, 20000)) {
        ui_error(T("WLAN nicht gefunden. Ich versuche es im Hintergrund weiter.", "Wi-Fi not found. I’ll keep trying in the background.", "No encuentro la wifi. Sigo intentándolo en segundo plano.", "Wi-Fi introuvable. Je réessaie en arrière-plan.", "Wi-Fi non trovato. Continuo a provare in background."));
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    net_time_start(g_cfg.zeitzone);

    rt_init(on_rt_state);
    rt_warm();
    if (!wake_init(on_wake, rt_push_audio)) halt(T("Wake-Word-Modell fehlt. Wurde die Partition 'model' mitgeflasht?", "Wake word model missing. Was the 'model' partition flashed?", "Falta el modelo de la palabra clave. ¿Se grabó la partición 'model'?", "Modèle du mot d’éveil absent. La partition 'model' a-t-elle été flashée ?", "Manca il modello della parola di attivazione. La partizione 'model' è stata scritta?"));
    if (tools_quiet_active()) {
        wake_set_listening(false);
        ui_quiet(tools_quiet_until_hour());
    } else {
        ui_idle();
    }
    ESP_LOGI(TAG, "Bereit. Sag \"%s\".", wake_word_name());

    time_t boot_now = time(NULL);
    struct tm boot_tm;
    localtime_r(&boot_now, &boot_tm);
    int last_min = boot_tm.tm_min;
    int idle_min = 0;      // Minuten im Ruhezustand, steuert den Bilderrahmen
    bool btn_prev = true;
    // Power-Taste: beim Start evtl. noch gedrueckt (Einschalten) -> erst nach Loslassen werten
    bool pwr_armed = false;
    int64_t pwr_down_us = 0;
    time_t last_tick = 0;
    for (;;) {
        ev_t e;
        while (xQueueReceive(s_ev, &e, pdMS_TO_TICKS(50)) == pdTRUE) {
            if (e.kind == EV_WAKE) start_session();
            else handle_rt(&e);
        }
        ui_tick();   // lange Antworten weiterblaettern
        console_poll();   // Befehle von der Konfigurationsseite
        bool screen_free = !rt_active() && !tools_alarm_active() && !tools_timer_visible() && !console_uploading() &&
                           time(NULL) >= s_hold_until;
        if (mp3_active()) {
            mp3_tick(time(NULL), screen_free);
            mp3_hold();
        }

        // Obere Taste (BOOT):
        //  kurz:  hat die Antwort mehrere Seiten, naechste Seite. Auf dem
        //         Startbildschirm: neue Firmware, Termine, Einkaufsliste, Todo-Liste, dann die letzte
        //         Anzeige und jeweils die davor (bei Antworten erst deren Seiten).
        //         Zeigt der Bilderrahmen ein Bild: zurueck zur Uhr. Sonst wie lang.
        //         Laufen MP3s: Pause und weiter.
        //  lang (ab 0,6 s): neue Firmware installieren, wenn die Frage danach zu sehen ist; MP3s beenden; auf dem Startbildschirm eine Frage starten,
        //         sonst abbrechen und zurueck zum Startbildschirm.
        bool btn = gpio_get_level(PIN_BTN_BOOT);
        int64_t t_us = esp_timer_get_time();
        static int64_t btn_down_us = 0;
        static bool btn_long_done = false;
        bool home_press = false;
        char ver[16];                      // Version der neuen Firmware
        // Beide Tasten: Werksreset. Zaehlt weder als Tastendruck noch als Ausschalten.
        int combo = reset_combo();
        if (combo) {
            btn_down_us = 0;
            pwr_down_us = 0;
            btn_prev = true;
            if (combo == 2 && !rt_active()) {   // abgebrochen; nach einem Gespraech raeumt RT_ENDED auf
                browse_end();
                if (tools_alarm_active()) tools_alarm_dismiss();
                tools_timer_hide();
                s_hold_until = 0;
                if (tools_quiet_active()) ui_quiet(tools_quiet_until_hour());
                else if (mp3_active()) mp3_show();
                else ui_idle();
            }
            continue;
        }
        if (btn_prev && !btn) { btn_down_us = t_us; btn_long_done = false; }
        if (!btn && btn_down_us && !btn_long_done && t_us - btn_down_us > 600000) {
            btn_long_done = true;          // lang gedrueckt: sofort reagieren, nicht erst beim Loslassen
            if (ui_update_visible()) run_update();
            else home_press = true;
        }
        if (!btn_prev && btn && btn_down_us) {
            if (!btn_long_done) {
                bool quiet = rt_active() || tools_alarm_active() || tools_quiet_active();
                if (s_gallery_next && !quiet) {
                    audio_tone(TONE_CLICK);
                    s_hold_until = time(NULL) + GALLERY_S;
                    gallery_step();
                } else if (mp3_active() && !quiet) {
                    s_hold_until = 0;
                    mp3_toggle();
                    mp3_hold();
                } else if (s_browse >= 0 && !quiet) {
                    // Beim Blaettern im Verlauf: erst die Seiten, dann die Anzeige davor
                    if (!ui_answer_last_page() && ui_answer_next_page()) {
                        audio_tone(TONE_CLICK);
                        if (s_hold_until < time(NULL) + 30) s_hold_until = time(NULL) + 30;
                    } else if (!browse_show(s_browse + 1)) {
                        home_press = true;   // aelteste erreicht: zurueck zum Startbildschirm
                    }
                } else if (ui_answer_next_page()) {
                    audio_tone(TONE_CLICK);
                    if (s_hold_until && s_hold_until < time(NULL) + 30) s_hold_until = time(NULL) + 30;
                } else if (ui_frame_active() && !quiet) {
                    audio_tone(TONE_CLICK);   // vom Bild zurueck zur Uhr
                    idle_min = 0;
                    ui_idle();
                } else if (!quiet && ui_is_idle() && update_available(ver, sizeof(ver))) {
                    audio_tone(TONE_CLICK);
                    ui_update_offer(ver);
                    s_hold_until = time(NULL) + 60;
                } else if (!quiet && (ui_is_idle() || ui_update_visible() || ui_home_index() >= 0)) {
                    // Startbildschirm: neue Firmware (falls es eine gibt), Termine, Einkaufsliste, Todo-Liste, dann der Verlauf
                    if (ui_home_page(ui_home_index() + 1)) {
                        audio_tone(TONE_CLICK);
                        s_hold_until = time(NULL) + 60;
                    } else if (!browse_show(0)) {
                        home_press = true;   // nichts mehr da: zurueck bzw. wie lang gedrueckt
                    }
                } else {
                    home_press = true;
                }
            }
            btn_down_us = 0;
        }
        if (home_press) {
            browse_end();
            bool gallery = s_gallery_next;
            gallery_set(false);
            if (console_uploading()) {
                // nichts: die Einrichtungsseite schickt gerade MP3s
            } else if (rt_active()) {
                audio_stop();
                audio_tone(TONE_CLICK);
                rt_stop();            // RT_ENDED zeigt dann den Startbildschirm
            } else if (tools_alarm_active() || tools_quiet_active() || !ui_is_idle() || gallery) {
                if (tools_alarm_active()) tools_alarm_dismiss();   // eine Geschichte bleibt in der Pause
                else mp3_stop();
                if (tools_quiet_active()) { tools_quiet_clear(); wake_set_listening(true); }
                audio_stop();
                audio_tone(TONE_CLICK);
                tools_timer_hide();
                s_hold_until = 0;
                if (mp3_active()) mp3_show();
                else ui_idle();
            } else {
                start_session();
            }
        }
        btn_prev = btn;

        // Power-Taste: 1 Sekunde halten = ausschalten (Akku: wirklich aus)
        bool pwr = gpio_get_level(PIN_BTN_PWR) == 0;
        int64_t now_us = esp_timer_get_time();
        if (!pwr && !pwr_armed) pwr_armed = true;
        if (pwr_armed) {
            if (pwr && !pwr_down_us) pwr_down_us = now_us;
            if (pwr && pwr_down_us && now_us - pwr_down_us > 1000000) power_off();
            if (!pwr) pwr_down_us = 0;   // kurzes Tippen: nichts, damit er nicht aus Versehen ausgeht
        }

        time_t now = time(NULL);
        if (now != last_tick) {
            last_tick = now;
            bool session = rt_active();
            tools_tick(session);
            start_planned(now);
            session = rt_active();
            cal_tick(now, session || mp3_playing() || models_busy());    // Kalender im Hintergrund laden
            models_tick(now, session || mp3_playing() || cal_busy());    // Modell-Liste, einmal am Tag
            if (s_gallery_next && (tools_alarm_active() || now >= s_hold_until)) gallery_set(false);
            else if (s_gallery_next && now >= s_gallery_next && !session) gallery_step();
            ui_departures_tick(now);   // Minuten der Abfahrtstafel herunterzaehlen
            // Neue Anzeigen erst nach dem Gespraech speichern: Schreiben in den Flash haelt
            // kurz alles an, was aus dem Flash laeuft, und das soll die Ansage nicht stoeren
            if (!session && !mp3_playing()) ui_history_flush();

            // Akku alle 10 s messen; bei 15 % einmal warnen, bei 2 % ausschalten
            static bool low_warned = false;
            if (now % 10 == 0) {
                battery_update();
                if (battery_present()) {
                    int pct = battery_percent();
                    if (pct <= 2 && !session) power_off();
                    if (pct <= 15 && !low_warned && !session && !mp3_playing()) {
                        low_warned = true;
                        audio_tone(TONE_LIMIT);
                        ui_low_battery(pct);
                        s_hold_until = now + 30;
                    }
                    if (pct >= 25) low_warned = false;
                }
            }
            if (!tools_quiet_active() && !session) wake_set_listening(true);
            struct tm t;
            localtime_r(&now, &t);
            bool idle_ok = !session && !tools_alarm_active() && !tools_timer_visible() && !tools_quiet_active() &&
                           !mp3_active() && !console_uploading();
            if (update_tick()) {               // die neue Version hat sich bewaehrt
                if (idle_ok && now >= s_hold_until) {
                    ui_update_done(esp_app_get_description()->version);
                    s_hold_until = now + 30;
                }
            }
            static char offered[16];           // jede neue Version einmal von selbst zeigen
            if (idle_ok && now >= s_hold_until && ui_is_idle() && update_available(ver, sizeof(ver)) && strcmp(ver, offered)) {
                strcpy(offered, ver);
                ui_update_offer(ver);
                s_hold_until = now + 120;
            }
            if (!idle_ok || now < s_hold_until) idle_min = 0;
            if (idle_ok && now >= s_hold_until && (t.tm_min != last_min || s_hold_until)) {
                last_min = t.tm_min;
                idle_min = s_hold_until ? 0 : idle_min + 1;
                s_hold_until = 0;
                browse_end();
                idle_show(idle_min);
            }
        }
    }
}
