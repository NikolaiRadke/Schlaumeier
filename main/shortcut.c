// Kurzbefehle ohne Sprachmodell, siehe shortcut.h
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lang.h"
#include "shortcut.h"

void text_normalize(const char *in, char *out, int cap)
{
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && n < cap - 2; p++) {
        unsigned char c = *p;
        if (c == 0xC3 && p[1] >= 0x80 && p[1] <= 0x9E) {   // Ä Ö Ü É … -> ä ö ü é …
            out[n++] = c; out[n++] = p[1] + 0x20; p++;
        } else if (c == 0xC2 && p[1] >= 0xA0 && p[1] <= 0xBF) {   // ¿ ¡ « » und Co.
            out[n++] = ' '; p++;
        } else if (c == 0xE2 && p[1] == 0x80 && p[2]) {   // ’ “ ” … – (Satzzeichen)
            out[n++] = ' '; p += 2;
        } else if (c >= 'A' && c <= 'Z') out[n++] = c + 32;
        else if (c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[n++] = c;
        else out[n++] = ' ';
    }
    out[n] = 0;
}

// Je Sprache, kleingeschrieben und ohne Leerzeichen: "To-do-Liste" wird zu "todoliste"
typedef struct { shortcut_t sc; const char *words[LANG_COUNT]; } entry_t;
static const entry_t CMDS[] = {
    { SC_GALLERY, {
        "bildergalerie bildgalerie galerie bilder fotos fotogalerie meinebilder diashow",
        "gallery picturegallery photogallery pictures photos mypictures myphotos slideshow",
        "galería galeria galeríadefotos galeríadeimágenes fotos imágenes",
        "galerie galeriephoto galeriephotos photos images diaporama",
        "galleria galleriafoto galleriadifoto foto immagini" } },
    { SC_DEPARTURES, {
        "abfahrten abfahrt abfahrtstabelle abfahrtstabellen abfahrttabelle abfahrtstafel abfahrtstafeln abfahrtsplan fahrplan",
        "departures departure departureboard timetable",
        "salidas horario horarios próximassalidas",
        "départs départ horaires prochainsdéparts",
        "partenze orario orari prossimepartenze" } },
    { SC_SHOPPING, {
        "einkaufsliste einkaufszettel einkaufliste",
        "shoppinglist groceries grocerylist",
        "listadelacompra listadecompras compra",
        "listedecourses courses listedescourses",
        "listadellaspesa spesa" } },
    { SC_TODO, {
        "todoliste todo todos aufgaben aufgabenliste",
        "todolist todo todos tasks tasklist",
        "tareas listadetareas pendientes",
        "tâches listedetâches listedestâches todo todoliste",
        "attività listadellecosedafare cosedafare todo" } },
    { SC_EVENTS, {
        "termine kalender terminkalender terminliste",
        "appointments calendar events schedule",
        "citas calendario agenda",
        "rendezvous calendrier agenda",
        "appuntamenti calendario agenda" } },
    { SC_WEATHER, {
        "wetter wetterbericht wettervorhersage",
        "weather weatherforecast forecast",
        "tiempo eltiempo pronóstico",
        "météo meteo",
        "meteo previsioni previsionideltempo" } },
    { SC_SKILLS, {
        "skills skill skillliste skillsliste installierteskills fähigkeiten erweiterungen",
        "skills skill skilllist skillslist installedskills",
        "skills skill habilidades",
        "skills skill compétences",
        "skills skill abilità competenze" } },
    { SC_STATUS, {
        "status info infos information informationen statusinfo systemstatus geräteinfo",
        "status info information systemstatus deviceinfo",
        "estado info información",
        "statut état info infos informations",
        "stato info informazioni" } },
    { SC_UPDATE, {
        "update updates softwareupdate firmwareupdate aktualisierung aktualisieren",
        "update updates softwareupdate firmwareupdate",
        "actualización actualizar actualizaciones update",
        "miseàjour misesàjour update",
        "aggiornamento aggiornamenti aggiorna update" } },
};
// Duerfen drumherum stehen, ohne dass es eine Frage wird
static const char *const EXTRA[LANG_COUNT] = {
    " der die das den meine mein bitte ", " the my please ", " la las el los mi mis por favor ",
    " la le les l ma mes s il te plaît ", " la le il i gli l mia mie miei per favore " };

static bool in_list(const char *list, const char *w)
{
    size_t n = strlen(w);
    for (const char *p = list; n && (p = strstr(p, w)); p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return true;
    return false;
}

shortcut_t shortcut_match(const char *t)
{
    if (!t || strlen(t) > 60) return SC_NONE;
    char norm[80], all[80] = "", core[80] = "", *save = NULL;
    text_normalize(t, norm, sizeof(norm));
    for (char *w = strtok_r(norm, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        strcat(all, w);
        if (!in_list(EXTRA[lang()], w)) strcat(core, w);
    }
    for (size_t i = 0; i < sizeof(CMDS) / sizeof(CMDS[0]); i++) {
        const char *list = CMDS[i].words[lang()];
        if (in_list(list, all) || in_list(list, core)) return CMDS[i].sc;
    }
    return SC_NONE;
}

// Nur Buchstaben und Ziffern, "ß" wie "ss": "Einmaleins-Quiz" wird zu "einmaleinsquiz"
static void squash(const char *in, char *out, int cap)
{
    int n = 0;
    for (const char *p = in; *p && n < cap - 2; p++) {
        if (*p == ' ') continue;
        if (!strncmp(p, "\xC3\x9F", 2)) { out[n++] = 's'; out[n++] = 's'; p++; }
        else out[n++] = *p;
    }
    out[n] = 0;
}

bool shortcut_skill(const char *t, const char *name)
{
    // "still": so versteht Whisper das Wort gern; ohne den Namen dahinter zaehlt es nicht
    static const char SKILL[] = "skill skills skil still stil habilidad compétence abilità";
    char norm[96], want[96], said[96];
    if (!t || strlen(t) > 80 || strlen(name) > 80) return false;
    text_normalize(name, norm, sizeof(norm));
    squash(norm, want, sizeof(want));
    text_normalize(t, norm, sizeof(norm));
    char *p = norm;
    for (int i = 0; i < 4; i++) {              // "Skill Fußball", "starte den Skill Fußball"
        while (*p == ' ') p++;
        char *end = p + strcspn(p, " ");
        bool last = !*end;
        *end = 0;
        bool hit = in_list(SKILL, p);
        if (last) return false;
        p = end + 1;
        if (!hit) continue;
        squash(p, said, sizeof(said));
        size_t s = strlen(said), w = strlen(want);
        // "Skill Einmaleins" meint "Einmaleins-Quiz", und "bitte" am Ende stoert nicht
        return s >= 4 && w >= 4 ? !strncmp(said, want, s < w ? s : w) : s && !strcmp(said, want);
    }
    return false;
}

// Richtig geschrieben, durch Komma getrennt
static const char *const HINTS[LANG_COUNT] = {
    "Skills,Skill,Status,Info,Bildergalerie,Abfahrten,Einkaufsliste,To-do-Liste,Termine,Wetter,Update",
    "Skills,Skill,Status,Info,Gallery,Departures,Shopping list,To-do list,Calendar,Weather,Update",
    "Skills,Skill,Estado,Info,Galería,Salidas,Lista de la compra,Tareas,Citas,Tiempo,Actualización",
    "Skills,Skill,Statut,Info,Galerie,Départs,Liste de courses,Tâches,Agenda,Météo,Mise à jour",
    "Skills,Skill,Stato,Info,Galleria,Partenze,Lista della spesa,Attività,Appuntamenti,Meteo,Aggiornamento" };

static volatile shortcut_t s_next;
void shortcut_set(shortcut_t s) { s_next = s; }
bool shortcut_pending(void) { return s_next != SC_NONE; }
shortcut_t shortcut_take(void) { shortcut_t s = s_next; s_next = SC_NONE; return s; }

#ifndef HOST_TEST
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "audio.h"
#include "battery.h"
#include "card.h"
#include "config.h"
#include "net.h"
#include "pics.h"
#include "skills.h"
#include "storage.h"
#include "tools.h"
#include "models.h"
#include "ui.h"
#include "update.h"
#include "usage.h"

int shortcut_hints(char out[][64], int max)
{
    int n = 0;
    for (const char *p = HINTS[lang()]; *p && n < max; n++) {
        size_t l = strcspn(p, ",");
        snprintf(out[n], 64, "%.*s", (int)l, p);
        p += l + (p[l] == ',');
    }
    int k = skills_names(out + n, max - n);
    if (k > max - n) k = max - n;
    for (int i = n, end = n + k; i < end; i++) {
        // Zeilenumbrueche und spitze Klammern lehnt die API ab
        if (!out[i][0] || strpbrk(out[i], "<>\r\n")) continue;
        if (i != n) memcpy(out[n], out[i], 64);
        n++;
    }
    return n;
}

static void status(void)
{
    char val[STATUS_ROWS][40], ip[16];
    status_row_t r[STATUS_ROWS];
    int n = 0, rssi = 0;
#define ROW(label, ...) do { snprintf(val[n], sizeof(val[n]), __VA_ARGS__); r[n].name = label; r[n].value = val[n]; n++; } while (0)
    bool wifi = net_info(ip, sizeof(ip), &rssi);
    ROW(T("WLAN", "Wi-Fi", "Wifi", "Wi-Fi", "Wi-Fi"), "%s", wifi ? g_cfg.wlan_ssid : T("getrennt", "offline", "sin conexión", "déconnecté", "non connesso"));
    if (wifi) ROW(T("Adresse", "Address", "Dirección", "Adresse", "Indirizzo"), "%s", ip);
    if (wifi) ROW(T("Empfang", "Signal", "Señal", "Signal", "Segnale"), "%d dBm", rssi);
    if (battery_present()) ROW(T("Akku", "Battery", "Batería", "Batterie", "Batteria"), "%d %%, %.2f V", battery_percent(), battery_mv() / 1000.0f);
    const usage_t *u = usage_get();
    ROW(T("Fragen", "Questions", "Preguntas", "Questions", "Domande"), "%d/%d, %.2f $", u->questions_today, g_cfg.tageslimit, u->cost_month);
    ROW(T("KI", "AI", "IA", "IA", "IA"), "%s", config_provider_name());
    ROW(T("Frei", "Free", "Libre", "Libre", "Libero"), "%.1f MB, RAM %u KB", storage_free_kb() / 1024.0f, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    int up = (int)(esp_timer_get_time() / 60000000);
    ROW(T("Läuft seit", "Uptime", "Activo", "Actif", "Attivo da"), "%d:%02d h", up / 60, up % 60);
    if (card_tracks() || pics_count()) ROW(T("Dateien", "Files", "Archivos", "Fichiers", "File"), T("%d Bilder, %d MP3s", "%d photos, %d MP3s", "%d fotos, %d MP3", "%d photos, %d MP3", "%d foto, %d MP3"), pics_count(), card_tracks());
#undef ROW
    ui_show_status(esp_app_get_description()->version, r, n);
}

int shortcut_run(shortcut_t s)
{
    audio_tone(TONE_DONE);
    bool end = false, shown = false;
    char *res = NULL;
    switch (s) {
        case SC_GALLERY:
            if (pics_show_next()) return 0;      // laeuft als Galerie weiter, siehe main.c
            ui_show_text(T("Bildergalerie", "Gallery", "Galería", "Galerie", "Galleria"),
                T("Hier sind noch keine Bilder. Auf der Einrichtungsseite kannst du welche hochladen.", "No pictures yet. You can upload some on the setup page.",
                  "Todavía no hay imágenes. Puedes subirlas en la página de configuración.", "Pas encore d’images. Tu peux en ajouter sur la page de configuration.",
                  "Non ci sono ancora immagini. Puoi caricarle nella pagina di configurazione."));
            return 30;
        case SC_DEPARTURES:
            if (!g_cfg.haltestellen[0]) {
                ui_show_text(T("Abfahrten", "Departures", "Salidas", "Départs", "Partenze"),
                    T("Trag auf der Einrichtungsseite unter „Ort und Termine“ deine Haltestellen ein.", "Enter your stops on the setup page under “Place and dates”.",
                      "Añade tus paradas en la página de configuración.", "Ajoute tes arrêts sur la page de configuration.", "Aggiungi le tue fermate nella pagina di configurazione."));
                return 30;
            }
            tools_replay_departures("", "");
            return 120;
        case SC_SHOPPING: res = tools_execute("liste", "{\"liste\":\"einkauf\",\"aktion\":\"anzeigen\"}", &end, &shown); break;
        case SC_TODO:     res = tools_execute("liste", "{\"liste\":\"todo\",\"aktion\":\"anzeigen\"}", &end, &shown); break;
        case SC_EVENTS:   res = tools_execute("termine", "{\"tage\":7}", &end, &shown); break;
        case SC_WEATHER:
            ui_face(FACE_THINKING, T("Moment…", "One moment…", "Un momento…", "Un instant…", "Un attimo…"));
            res = tools_execute("wetter", "{}", &end, &shown);
            break;
        case SC_SKILLS: {
            enum { SHOW = 9 };         // so viele Zeilen passen aufs Display
            char names[SHOW][64];
            const char *items[SHOW];
            int n = skills_names(names, SHOW), rows = n > SHOW ? SHOW : n;
            for (int i = 0; i < rows; i++) items[i] = names[i];
            if (n > SHOW) snprintf(names[SHOW - 1], 64, T("%d weitere", "%d more", "%d más", "%d autres", "altri %d"), n - SHOW + 1);
            if (n) ui_show_list("Skills", items, rows);
            else ui_show_text("Skills", T("Noch keine Skills installiert. Auf der Einrichtungsseite kannst du welche anlegen.", "No skills installed yet. You can add some on the setup page.",
                "Todavía no hay skills. Puedes añadirlas en la página de configuración.", "Pas encore de skills. Tu peux en ajouter sur la page de configuration.",
                "Non ci sono ancora skill. Puoi aggiungerle nella pagina di configurazione."));
            return 60;
        }
        case SC_STATUS: status(); return 60;
        case SC_UPDATE: {
            char v[16], msg[200];
            if (update_available(v, sizeof(v))) { ui_update_offer(v); return 60; }
            snprintf(msg, sizeof(msg), T("Ich habe Version %s und kenne keine neuere. Ich schaue jetzt noch einmal nach.", "I’m on version %s and don’t know of a newer one. I’ll check again now.",
                "Tengo la versión %s y no conozco ninguna más nueva. Voy a mirar otra vez.", "J’ai la version %s et n’en connais pas de plus récente. Je vérifie encore une fois.",
                "Ho la versione %s e non ne conosco una più recente. Controllo di nuovo."), esp_app_get_description()->version);
            ui_show_text(T("Update", "Update", "Actualización", "Mise à jour", "Aggiornamento"), msg);
            models_refresh();
            return 30;
        }
        default: return 0;
    }
    free(res);
    if (!shown) {
        if (s == SC_WEATHER) ui_error(T("Der Wetterdienst ist gerade nicht erreichbar.", "The weather service is unavailable right now.", "El servicio meteorológico no está disponible ahora.", "Le service météo est indisponible pour le moment.", "Il servizio meteo non è raggiungibile al momento."));
        else ui_show_text(T("Termine", "Appointments", "Citas", "Rendez-vous", "Appuntamenti"),
                T("Es ist kein Kalender eingetragen oder er ist noch nicht geladen.", "No calendar is set up, or it hasn’t loaded yet.", "No hay ningún calendario configurado o aún no se ha cargado.",
                  "Aucun calendrier n’est configuré, ou il n’est pas encore chargé.", "Nessun calendario configurato, oppure non è ancora stato caricato."));
        return 30;
    }
    return 120;
}
#endif
