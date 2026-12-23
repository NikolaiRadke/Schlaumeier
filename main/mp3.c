// MP3-Spieler (siehe mp3.h). Eine eigene Task liest und dekodiert, player_task in audio.c gibt aus.
// Pause ist dasselbe wie Stoppen, nur bleibt die Stelle im Speicher: So sind Task, Karte und
// Puffer weg, und fuer ein Gespraech ist wieder genug interner RAM da.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "audio.h"
#include "card.h"
#include "lang.h"
#include "mp3file.h"
#include "storage.h"
#include "tools.h"
#include "ui.h"
#include "wake.h"
#include "mp3.h"

static const char *TAG = "mp3";

#define POS_FILE    "mp3.txt"     // gemerkte Stellen: Geschichte \t Datei \t Byte \t ms, neueste zuerst
#define POS_MAX     30
#define SAVE_S      300           // so oft auch waehrend des Abspielens merken
#define PAUSE_MAX_S (30 * 60)     // danach zurueck zur Uhr
#define NAME_LEN    204
#define IO_BUF      4096
#define RING        128           // Frames, die noch im Ausgabepuffer stecken koennen

enum { ST_OFF, ST_PLAY, ST_PAUSE };
enum { END_NONE, END_STOPPED, END_DONE, END_ERROR };

static int s_state = ST_OFF;
static char *s_dir;               // Ordner unter mp3/
static char **s_files;            // Dateinamen in Reihenfolge
static int s_n;
static EXT_RAM_BSS_ATTR char s_name[NAME_LEN];   // Kennung in POS_FILE: Ordner oder Dateiname
static time_t s_since;            // Beginn der Pause
static time_t s_saved;            // zuletzt gemerkt

// Von der Task geschrieben, sonst nur gelesen
static volatile int s_track;
static volatile uint32_t s_off, s_ms, s_kbps;
static volatile int s_permille;
static volatile bool s_stop;
static volatile int s_end;
static TaskHandle_t s_task;

// Wunsch aus dem Gespraech (Werkzeug-Task), ausgefuehrt nach dessen Ende
enum { WANT_NOTHING, WANT_PLAY, WANT_STOP };
static volatile int s_want;
static EXT_RAM_BSS_ATTR char s_want_name[NAME_LEN];
static int s_want_track;          // -1 = an der gemerkten Stelle

// ---- Namen --------------------------------------------------------------------------
static const char *key_of(const album_t *a) { return a->dir[0] ? a->dir : a->tracks[0].file; }

// "Sams/CD 1" -> "Sams – CD 1", "Lied.mp3" -> "Lied"
static void nice(const char *in, char *out, size_t cap)
{
    size_t n = 0, len = strlen(in);
    if (name_is_mp3(in)) len -= 4;
    for (size_t i = 0; i < len && n + 6 < cap; i++) {
        if (in[i] == '/') n += snprintf(out + n, cap - n, " – ");
        else out[n++] = in[i] == '_' ? ' ' : in[i];
    }
    out[n] = 0;
}

// ---- Gemerkte Stellen ---------------------------------------------------------------
static bool pos_get(const char *name, char *file, uint32_t *off, uint32_t *ms)
{
    char *txt = storage_read(POS_FILE, NULL);
    bool hit = false;
    size_t nl = strlen(name);
    char *save = NULL;
    for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l && !hit; l = strtok_r(NULL, "\n", &save)) {
        if (strncmp(l, name, nl) || l[nl] != '\t') continue;
        char *f = l + nl + 1, *t = strchr(f, '\t');
        unsigned long o, m;
        if (!t || sscanf(t + 1, "%lu\t%lu", &o, &m) != 2) break;
        *t = 0;
        snprintf(file, NAME_LEN, "%s", f);
        *off = o;
        *ms = m;
        hit = true;
    }
    free(txt);
    return hit;
}

// Neueste Stelle nach vorn; file = NULL vergisst sie (fertig gehoert)
static void pos_put(const char *name, const char *file, uint32_t off, uint32_t ms)
{
    char *txt = storage_read(POS_FILE, NULL);
    size_t cap = (txt ? strlen(txt) : 0) + 2 * NAME_LEN + 40;
    char *out = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!out) { free(txt); return; }
    int n = 0, rows = 0;
    out[0] = 0;
    if (file) { n = snprintf(out, cap, "%s\t%s\t%lu\t%lu\n", name, file, (unsigned long)off, (unsigned long)ms); rows = 1; }
    size_t nl = strlen(name);
    char *save = NULL;
    for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l && rows < POS_MAX; l = strtok_r(NULL, "\n", &save)) {
        if (!strncmp(l, name, nl) && l[nl] == '\t') continue;
        n += snprintf(out + n, cap - n, "%s\n", l);
        rows++;
    }
    if (!storage_write_safe(POS_FILE, out)) ESP_LOGW(TAG, "Stelle nicht gespeichert");
    free(out);
    free(txt);
}

// Beim Wiederfinden darf es ein paar Sekunden frueher losgehen, das hilft beim Reinkommen
static void remember(void)
{
    uint32_t off = s_off, ms = s_ms, back = 5 * s_kbps * 125;
    if (off > back) { off -= back; ms = ms > 5000 ? ms - 5000 : 0; }
    else off = ms = 0;
    pos_put(s_name, s_files[s_track], off, ms);
    s_saved = time(NULL);
}

// ---- Task ---------------------------------------------------------------------------
typedef struct { uint32_t off, ms; int samples; } frame_t;
typedef struct { mp3file_t f; int16_t pcm[MP3_PCM]; frame_t ring[RING]; char path[2 * NAME_LEN + 20]; } work_t;

static int play_file(work_t *w, uint8_t *io, uint32_t off, uint32_t ms)
{
    snprintf(w->path, sizeof(w->path), CARD_MP3 "/%s%s%s", s_dir, s_dir[0] ? "/" : "", s_files[s_track]);
    s_off = off;
    s_ms = ms;
    if (!mp3file_open(&w->f, w->path, io, IO_BUF)) return END_ERROR;
    if (off) mp3file_seek(&w->f, off);
    int64_t busy = 0;
    double t_ms = ms;
    uint32_t span = w->f.size - w->f.start, logged = 0, frames = 0;
    int ret = END_NONE;
    while (!s_stop) {
        int64_t t0 = esp_timer_get_time();
        int n = mp3file_next(&w->f, w->pcm);
        busy += esp_timer_get_time() - t0;
        if (!n) {
            // Eine kaputte Datei haelt die Geschichte nicht auf, eine gezogene Karte schon
            if (w->f.fail) ret = END_ERROR;
            else if (!frames) ESP_LOGW(TAG, "%s enthaelt kein MP3", s_files[s_track]);
            break;
        }
        if (!audio_music_rate(w->f.hz)) { ret = END_ERROR; break; }
        if (w->f.channels == 2)
            for (int i = 0; i < n; i++) w->pcm[i] = (w->pcm[2 * i] + w->pcm[2 * i + 1]) / 2;
        w->ring[frames % RING] = (frame_t) { w->f.frame_off, (uint32_t)t_ms, n };
        frames++;
        t_ms += 1000.0 * n / w->f.hz;
        audio_music_write(w->pcm, n);
        // Was gerade zu hoeren ist, liegt um den Pufferinhalt weiter vorn
        int left = audio_music_buffered();
        uint32_t k = frames - 1;
        for (; left > w->ring[k % RING].samples && k > 0 && frames - k < RING; k--) left -= w->ring[k % RING].samples;
        s_off = w->ring[k % RING].off;
        s_ms = w->ring[k % RING].ms;
        s_kbps = w->f.kbps;
        s_permille = span ? (int)(1000ULL * (s_off - w->f.start) / span) : 0;
        if (!logged && t_ms - ms > 20000) {
            logged = 1;
            ESP_LOGI(TAG, "%d Hz, %d kbit/s, Dekodieren und Lesen: %d %% eines Kerns, intern frei %u", w->f.hz, w->f.kbps,
                     (int)(busy / 10 / (t_ms - ms)), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        }
        while (!s_stop && audio_music_buffered() > w->f.hz * 6 / 5) vTaskDelay(pdMS_TO_TICKS(20));
    }
    mp3file_close(&w->f);
    return s_stop ? END_STOPPED : ret;
}

static void mp3_task(void *arg)
{
    work_t *w = heap_caps_malloc(sizeof(work_t), MALLOC_CAP_SPIRAM);
    uint8_t *io = heap_caps_malloc(IO_BUF, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    int r = END_ERROR;
    if (w && io) {
        for (;;) {
            r = play_file(w, io, s_off, s_ms);
            if (r != END_NONE) break;
            if (s_track + 1 >= s_n) { r = END_DONE; break; }
            s_off = s_ms = 0;
            s_permille = 0;
            s_track++;
        }
        // Was vor Schluss oder Fehler schon im Puffer ist, noch ausspielen
        while (r != END_STOPPED && !s_stop && audio_music_buffered() > 0) vTaskDelay(pdMS_TO_TICKS(20));
    } else {
        ESP_LOGE(TAG, "zu wenig Speicher");
    }
    free(w);
    free(io);
    s_end = r;
    vTaskSuspend(NULL);          // aufgeraeumt wird in halt()
}

// ---- Steuern (Hauptschleife) --------------------------------------------------------
static void halt(void)
{
    if (!s_task) return;
    s_stop = true;
    while (s_end == END_NONE) vTaskDelay(1);
    while (eTaskGetState(s_task) != eSuspended) vTaskDelay(1);
    vTaskDeleteWithCaps(s_task);
    s_task = NULL;
    audio_music_end();
    card_close();
    wake_pause(false);
}

static void forget(void)
{
    for (int i = 0; i < s_n; i++) free(s_files[i]);
    free(s_files);
    free(s_dir);
    s_files = NULL;
    s_dir = NULL;
    s_n = 0;
    s_state = ST_OFF;
}

static void complain(const char *msg)
{
    ui_error(msg);
    audio_tone(TONE_ERROR);
}

static const char *card_problem(card_state_t st)
{
    if (st == CARD_BAD) return T("Ich kann die Speicherkarte nicht lesen. Sie braucht das Format FAT32.", "I can’t read the memory card. It needs the FAT32 format.", "No puedo leer la tarjeta. Necesita el formato FAT32.", "Je ne peux pas lire la carte. Il lui faut le format FAT32.", "Non riesco a leggere la scheda. Serve il formato FAT32.");
    return T("Ich finde keine Speicherkarte.", "I can’t find a memory card.", "No encuentro la tarjeta de memoria.", "Je ne trouve pas de carte mémoire.", "Non trovo la scheda di memoria.");
}

// Ab s_track, s_off, s_ms abspielen
static bool run(void)
{
    tools_timer_hide();          // laeuft weiter und klingelt, zeichnet aber nicht
    audio_music_begin();
    wake_pause(true);
    card_state_t st = card_open();
    s_stop = false;
    s_end = END_NONE;
    ESP_LOGI(TAG, "%s, %d von %d, intern frei %u", s_name, s_track + 1, s_n, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    // Stack im PSRAM (minimp3 braucht 16 KB): die Task fasst den Flash nicht an
    if (st == CARD_OK && xTaskCreatePinnedToCoreWithCaps(mp3_task, "mp3", 32 * 1024, NULL, 5, &s_task, 1,
                                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
        s_state = ST_PLAY;
        s_saved = time(NULL);
        return true;
    }
    s_task = NULL;
    if (st == CARD_OK) card_close();
    audio_music_end();
    wake_pause(false);
    complain(card_problem(st));
    return false;
}

void mp3_init(void)
{
    card_init();
    card_scan();
}

bool mp3_active(void) { return s_state != ST_OFF; }
bool mp3_playing(void) { return s_state == ST_PLAY; }

void mp3_pause(void)
{
    if (s_state != ST_PLAY) return;
    halt();
    s_state = ST_PAUSE;
    s_since = time(NULL);
    remember();
}

void mp3_stop(void)
{
    if (s_state == ST_PLAY) mp3_pause();
    if (s_state != ST_OFF) forget();
}

void mp3_toggle(void)
{
    if (s_state == ST_PLAY) {
        mp3_pause();
        audio_tone(TONE_CLICK);
        mp3_show();
    } else if (s_state == ST_PAUSE) {
        audio_tone(TONE_CLICK);
        if (run()) mp3_show();
        else forget();
    }
}

void mp3_show(void)
{
    if (s_state == ST_OFF) return;
    char *title = malloc(2 * 256);
    if (!title) return;
    char *track = title + 256;
    nice(s_name, title, 256);
    if (s_n > 1) nice(s_files[s_track], track, 256);
    else track[0] = 0;
    ui_show_player(title, track, s_track + 1, s_n, s_ms / 1000, s_permille, s_state == ST_PAUSE);
    free(title);
}

static bool start(const char *name, int track)
{
    mp3_stop();
    card_lock();
    const album_t *all, *a = NULL;
    int n = card_albums(&all);
    for (int i = 0; i < n && !a; i++) if (!strcmp(key_of(&all[i]), name)) a = &all[i];
    if (a) {
        s_dir = strdup(a->dir);
        s_files = heap_caps_calloc(a->n, sizeof(char *), MALLOC_CAP_SPIRAM);
        for (s_n = 0; s_files && s_n < a->n; s_n++)
            if (!(s_files[s_n] = strdup(a->tracks[s_n].file))) break;
    }
    card_unlock();
    if (!s_dir || !s_n) { forget(); return false; }
    snprintf(s_name, sizeof(s_name), "%s", name);
    s_track = track > 0 && track < s_n ? track : 0;
    s_off = s_ms = s_kbps = 0;
    s_permille = 0;
    if (track < 0) {
        char *file = malloc(NAME_LEN);
        uint32_t off, ms;
        if (file && pos_get(name, file, &off, &ms))
            for (int i = 0; i < s_n; i++) if (!strcmp(s_files[i], file)) { s_track = i; s_off = off; s_ms = ms; break; }
        free(file);
    }
    if (run()) return true;
    forget();
    return false;
}

bool mp3_after_session(bool cancelled)
{
    int want = s_want;
    s_want = WANT_NOTHING;
    if (cancelled || want == WANT_NOTHING) return false;
    if (want == WANT_STOP) {
        mp3_stop();
        ui_idle();
        return true;
    }
    if (start(s_want_name, s_want_track)) mp3_show();
    return true;
}

void mp3_tick(time_t now, bool screen_free)
{
    if (s_state == ST_OFF) return;
    static int shown_track, shown_min;
    if (s_state == ST_PLAY && s_end != END_NONE) {
        int end = s_end;
        halt();
        if (end == END_DONE) {
            pos_put(s_name, NULL, 0, 0);
            forget();
            ui_idle();
        } else {
            ESP_LOGW(TAG, "abgebrochen bei Stueck %d", s_track + 1);
            remember();
            forget();
            complain(T("Ich kann die Geschichte nicht weiterlesen. Steckt die Speicherkarte richtig?", "I can’t read on. Is the memory card in properly?", "No puedo seguir leyendo. ¿Está bien puesta la tarjeta?", "Je ne peux pas continuer. La carte est-elle bien insérée ?", "Non riesco a continuare. La scheda è inserita bene?"));
        }
        return;
    }
    if (s_state == ST_PLAY && now - s_saved >= SAVE_S) remember();
    if (s_state == ST_PAUSE && now - s_since >= PAUSE_MAX_S && screen_free) {
        mp3_stop();
        ui_idle();
        return;
    }
    if (!screen_free) return;
    int min = s_ms / 60000;
    if (!ui_player_visible() || s_track != shown_track || min != shown_min) {
        shown_track = s_track;
        shown_min = min;
        mp3_show();
    }
}

// ---- Werkzeug "abspielen" -----------------------------------------------------------
cJSON *mp3_tool(void)
{
    if (!card_tracks()) return NULL;
    static const char *const ACT[] = { "abspielen", "weiter", "stopp", "liste" };
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "type", "function");
    cJSON_AddStringToObject(t, "name", "abspielen");
    cJSON_AddStringToObject(t, "description", M(
        "Spielt Hörgeschichten und Musik von der Speicherkarte. abspielen: starten, mit titel (er macht da weiter, wo man aufgehört hat); "
        "weiter: das Letzte fortsetzen; stopp: beenden; liste: was es gibt.",
        "Plays audio stories and music from the memory card. abspielen: start, with titel (it continues where the user left off); "
        "weiter: resume the last one; stopp: stop; liste: what is available."));
    cJSON *par = cJSON_AddObjectToObject(t, "parameters");
    cJSON_AddStringToObject(par, "type", "object");
    cJSON *props = cJSON_AddObjectToObject(par, "properties");
    cJSON *a = cJSON_AddObjectToObject(props, "aktion");
    cJSON_AddStringToObject(a, "type", "string");
    cJSON *en = cJSON_AddArrayToObject(a, "enum");
    for (int i = 0; i < 4; i++) cJSON_AddItemToArray(en, cJSON_CreateString(ACT[i]));
    cJSON *n = cJSON_AddObjectToObject(props, "titel");
    cJSON_AddStringToObject(n, "type", "string");
    cJSON_AddStringToObject(n, "description", M("Name der Geschichte, des Ordners oder des Lieds, so wie genannt", "Name of the story, folder or song, as the user said it"));
    cJSON *k = cJSON_AddObjectToObject(props, "kapitel");
    cJSON_AddStringToObject(k, "type", "integer");
    cJSON_AddStringToObject(k, "description", M("Nur wenn ein bestimmtes Kapitel gewünscht ist; 1 = von vorn", "Only if a particular chapter is requested; 1 = from the beginning"));
    cJSON_AddItemToArray(cJSON_AddArrayToObject(par, "required"), cJSON_CreateString("aktion"));
    return t;
}

static char *answer(cJSON *o)
{
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}

static char *fail(const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, M("fehler", "error"), msg);
    return answer(o);
}

static char *list(bool *widget)
{
    enum { SHOWN = 9, TOLD = 60 };
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, M("geschichten", "stories"));
    char (*rows)[128] = heap_caps_malloc(SHOWN * 128, MALLOC_CAP_SPIRAM);
    const char *items[SHOWN];
    card_lock();
    const album_t *all;
    int n = card_albums(&all), k = 0;
    char buf[256];
    for (int i = 0; i < n && i < TOLD; i++) {
        nice(key_of(&all[i]), buf, sizeof(buf));
        cJSON_AddItemToArray(arr, cJSON_CreateString(buf));
        if (rows && k < SHOWN) { snprintf(rows[k], 128, "%.120s", buf); items[k] = rows[k]; k++; }
    }
    card_unlock();
    cJSON_AddNumberToObject(o, M("anzahl", "count"), n);
    cJSON_AddStringToObject(o, M("hinweis", "note"), M("Die ersten stehen auf dem Display. Nenne höchstens fünf und frag, was es sein soll.",
        "The first ones are on the display. Name at most five and ask which one it should be."));
    if (k) { ui_show_list(T("Geschichten", "Stories", "Historias", "Histoires", "Storie"), items, k); *widget = true; }
    free(rows);
    return answer(o);
}

// Passende Geschichte suchen: erst Ordner und einzelne Dateien, dann die Dateien in den Ordnern.
// Rueckgabe NULL = gefunden (name, track), sonst die Antwort fuers Modell.
static char *find(const char *query, char *name, int *track)
{
    enum { CAND = 8 };
    card_lock();
    const album_t *all;
    int n = card_albums(&all), best = 0, hits = 0, at = -1, cand[CAND];
    bool best_exact = false;
    for (int i = 0; i < n; i++) {
        bool ex;
        int s = name_match(query, key_of(&all[i]), &ex);
        if (s < 60 || s < best || (s == best && best_exact && !ex)) continue;
        if (s > best || (ex && !best_exact)) hits = 0;
        best = s;
        best_exact = ex;
        if (!hits) at = i;
        if (hits < CAND) cand[hits] = i;
        hits++;
    }
    *track = -1;
    // Ein Lied oder Kapitel mit genau diesem Namen schlaegt einen Ordner, der nur ungefaehr passt
    if (best < 100) {
        int fb = best > 60 ? best : 60;
        for (int i = 0; i < n; i++) {
            if (!all[i].dir[0]) continue;
            for (int k = 0; k < all[i].n; k++) {
                int s = name_match(query, all[i].tracks[k].file, NULL);
                if (s > fb) { fb = s; at = i; *track = k; hits = 1; }
            }
        }
    }
    char *out = NULL;
    if (hits == 1) {
        snprintf(name, NAME_LEN, "%s", key_of(&all[at]));
    } else {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, M("fehler", "error"), hits ? M("Mehrere passen. Frag kurz, welche gemeint ist.", "Several match. Briefly ask which one is meant.")
            : M("Nicht gefunden. Passt eine von diesen offensichtlich, ruf abspielen noch einmal mit genau diesem titel auf, sonst sag, dass es sie nicht gibt.",
                "Not found. If one of these obviously matches, call abspielen again with exactly that titel, otherwise say that it isn't there."));
        cJSON *arr = cJSON_AddArrayToObject(o, M("geschichten", "stories"));
        char buf[256];
        int m = hits ? (hits < CAND ? hits : CAND) : (n < 60 ? n : 60);
        for (int i = 0; i < m; i++) {
            nice(key_of(&all[hits ? cand[i] : i]), buf, sizeof(buf));
            cJSON_AddItemToArray(arr, cJSON_CreateString(buf));
        }
        out = answer(o);
    }
    card_unlock();
    return out;
}

char *mp3_tool_run(const cJSON *args, bool *end_session, bool *widget)
{
    const cJSON *j = cJSON_GetObjectItemCaseSensitive(args, "aktion");
    const char *act = cJSON_IsString(j) ? j->valuestring : "abspielen";
    j = cJSON_GetObjectItemCaseSensitive(args, "titel");
    const char *title = cJSON_IsString(j) ? j->valuestring : "";
    j = cJSON_GetObjectItemCaseSensitive(args, "kapitel");
    int chapter = cJSON_IsNumber(j) ? j->valueint : 0;
    if (!strcmp(act, "liste")) return list(widget);
    if (!strcmp(act, "stopp")) {
        s_want = WANT_STOP;
        *end_session = true;
        return strdup("{\"ok\":true}");
    }
    char *name = malloc(NAME_LEN);
    if (!name) return fail("RAM");
    int track = -1;
    if (title[0] && strcmp(act, "weiter")) {
        char *err = find(title, name, &track);
        ESP_LOGI(TAG, "gesucht: \"%s\", %s", title, err ? "nicht eindeutig gefunden" : name);
        if (err) { free(name); return err; }
    } else if (mp3_active()) {
        snprintf(name, NAME_LEN, "%s", s_name);
    } else {
        // Zuletzt gehoert: erste Zeile
        char *txt = storage_read(POS_FILE, NULL), *tab = txt ? strchr(txt, '\t') : NULL;
        if (tab) { *tab = 0; snprintf(name, NAME_LEN, "%s", txt); }
        free(txt);
        if (!tab) { free(name); return fail(M("Es gibt nichts zum Fortsetzen. Frag, was du abspielen sollst.", "There is nothing to resume. Ask what to play.")); }
    }
    if (chapter > 0) track = chapter - 1;
    snprintf(s_want_name, sizeof(s_want_name), "%s", name);
    s_want_track = track;
    s_want = WANT_PLAY;
    free(name);
    *end_session = true;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    char buf[256];
    nice(s_want_name, buf, sizeof(buf));
    cJSON_AddStringToObject(o, "titel", buf);
    cJSON_AddStringToObject(o, M("hinweis", "note"), M("Es startet, sobald du ausgeredet hast. Sag nur zwei, drei Wörter wie \"Viel Spaß!\" und stell keine Frage.",
        "It starts as soon as you stop talking. Say only two or three words such as \"Enjoy!\" and don't ask anything."));
    return answer(o);
}
