// Werkzeuge, die das Sprachmodell aufrufen kann.
#include "esp_attr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "esp_log.h"
#include "nvs.h"
#include "config.h"
#include "storage.h"
#include "usage.h"
#include "audio.h"
#include "weather.h"
#include "search.h"
#include "table.h"
#include "esp_timer.h"
#include "image.h"
#include "transit.h"
#include "battery.h"
#include "ui.h"
#include "todo.h"
#include "tools.h"
#include "lang.h"
#include "skills.h"
#include "memory.h"
#include "shortcut.h"
#include "cal.h"
#include "pics.h"
#include "mp3.h"
#include "home.h"

#define TIMETABLE_TXT T("Ich schaue auf den Fahrplan…", "Checking the timetable…", "Miro el horario…", "Je regarde les horaires…", "Guardo l’orario…")

static const char *TAG = "tools";

// ---- Definitionen ------------------------------------------------------------
// Als JSON-Text, damit sie leicht zu lesen und zu aendern sind.
static const char *TOOLS_JSON_DE =
"["
"{\"type\":\"function\",\"name\":\"zeige_an\","
 "\"description\":\"Zeigt etwas auf dem kleinen Schwarz-Weiss-Display an (200x200 Pixel). Nutze es, wenn eine Anzeige beim Zuhoeren hilft.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"art\":{\"type\":\"string\",\"enum\":[\"text\",\"zahl\",\"liste\",\"tabelle\",\"balken\",\"qr\"],\"description\":\"text: kurzer Text; zahl: eine grosse Zahl mit Einheit; liste: Stichpunkte; tabelle: Zeilen mit Spalten; balken: kleines Balkendiagramm; qr: QR-Code fuer einen Link\"},"
  "\"titel\":{\"type\":\"string\",\"description\":\"Kurze Ueberschrift, hoechstens 16 Zeichen\"},"
  "\"text\":{\"type\":\"string\",\"description\":\"Text (bei text, zahl als Unterzeile) oder Inhalt des QR-Codes\"},"
  "\"zahl\":{\"type\":\"string\",\"description\":\"Die Zahl als Text, z. B. '42' oder '3,14'\"},"
  "\"einheit\":{\"type\":\"string\"},"
  "\"eintraege\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"Stichpunkte, Beschriftungen der Balken oder Tabellenzeilen. Tabellenzeile: Spalten mit | getrennt, z. B. '1|Hertha|42', hoechstens 7 Spalten und 10 Zeilen, kurze Texte. > am Anfang hebt die Zeile hervor, - allein ist ein Trennstrich\"},"
  "\"kopf\":{\"type\":\"string\",\"description\":\"Nur tabelle: Kopfzeile, Spalten mit | getrennt, darf fehlen\"},"
  "\"werte\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"description\":\"Werte der Balken\"}"
 "},\"required\":[\"art\"]}},"
"{\"type\":\"function\",\"name\":\"bild\","
 "\"description\":\"Zeigt ein Foto aus der Wikipedia auf dem Display (schwarz-weiss). Gut fuer bekannte Bauwerke, Orte, Tiere, Pflanzen, Fahrzeuge, Kunstwerke und beruehmte Personen. Nicht fuer Privatpersonen.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"suchbegriff\":{\"type\":\"string\",\"description\":\"Name des deutschen Wikipedia-Artikels, z. B. 'Eiffelturm' oder 'Rotkehlchen'\"}},\"required\":[\"suchbegriff\"]}},"
"{\"type\":\"function\",\"name\":\"wetter\","
 "\"description\":\"Aktuelles Wetter und die naechsten zwei Tage am Standort. Zeigt das Wetter auch auf dem Display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"abfahrten\","
 "\"description\":\"Naechste Abfahrten von Bus und Bahn an einer Haltestelle in ganz Deutschland, mit Echtzeit, wo vorhanden. Ohne haltestelle: die Heimat-Haltestellen. Zeigt eine Abfahrtstafel auf dem Display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"haltestelle\":{\"type\":\"string\",\"description\":\"Name der Haltestelle, ausserhalb des eigenen Orts mit Stadt, z. B. 'Hamburg Dammtor'. Leer lassen fuer die Heimat-Haltestellen.\"},"
  "\"linie\":{\"type\":\"string\",\"description\":\"Nur diese Linie, z. B. 'M4' oder '255'. Sonst weglassen.\"}"
 "}}},"
"{\"type\":\"function\",\"name\":\"verbindung\","
 "\"description\":\"Sucht eine Verbindung mit Bus und Bahn von Tuer zu Tuer, mit Fusswegen und Umstiegen. Fuer 'Wie komme ich zu ...?' oder 'Wann muss ich los?'. Zeigt sie auf dem Display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"nach\":{\"type\":\"string\",\"description\":\"Ziel: Haltestelle, Adresse oder Ort, mit Stadt, wenn ausserhalb. 'zuhause' fuer die Heimatadresse.\"},"
  "\"von\":{\"type\":\"string\",\"description\":\"Start. Weglassen fuer zuhause, auch bei 'ab hier'.\"},"
  "\"zeit\":{\"type\":\"string\",\"description\":\"Lokale Zeit JJJJ-MM-TT HH:MM. Weglassen fuer jetzt.\"},"
  "\"ankunft\":{\"type\":\"boolean\",\"description\":\"true, wenn man zu dieser Zeit da sein will\"}"
 "},\"required\":[\"nach\"]}},"
"{\"type\":\"function\",\"name\":\"merke\","
 "\"description\":\"Merkt sich dauerhaft eine Information ueber den Nutzer oder seinen Alltag.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"notiz\":{\"type\":\"string\"}},\"required\":[\"notiz\"]}},"
"{\"type\":\"function\",\"name\":\"vergiss\","
 "\"description\":\"Loescht gemerkte Notizen, die das Stichwort enthalten.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"stichwort\":{\"type\":\"string\"}},\"required\":[\"stichwort\"]}},"
"{\"type\":\"function\",\"name\":\"timer\","
 "\"description\":\"Stellt einen Timer. sekunden=0 bricht den laufenden Timer ab.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"sekunden\":{\"type\":\"integer\"},\"name\":{\"type\":\"string\",\"description\":\"z. B. 'Eier'\"}},\"required\":[\"sekunden\"]}},"
"{\"type\":\"function\",\"name\":\"erinnere\","
 "\"description\":\"Legt eine Erinnerung zu einer Uhrzeit an. Das Geraet klingelt dann und zeigt den Text.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"zeit\":{\"type\":\"string\",\"description\":\"Lokale Zeit im Format JJJJ-MM-TT HH:MM\"},\"text\":{\"type\":\"string\"}},\"required\":[\"zeit\",\"text\"]}},"
"{\"type\":\"function\",\"name\":\"liste\","
 "\"description\":\"Einkaufsliste und Todo-Liste. Beide stehen auch auf dem Ruhebildschirm. Was man kaufen will, kommt auf die Einkaufsliste, Aufgaben (\\\"Ich muss noch ...\\\") auf die Todo-Liste. Erledigtes oder Gekauftes wird entfernt.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"liste\":{\"type\":\"string\",\"enum\":[\"einkauf\",\"todo\"]},\"aktion\":{\"type\":\"string\",\"enum\":[\"hinzufuegen\",\"entfernen\",\"anzeigen\",\"leeren\"]},\"eintrag\":{\"type\":\"string\"}},\"required\":[\"liste\",\"aktion\"]}},"
"{\"type\":\"function\",\"name\":\"verbrauch\","
 "\"description\":\"Kosten und Anzahl der Fragen heute und im Monat, dazu der Akkustand in Prozent (-1 = kein Akku). Zeigt die Kosten auch auf dem Display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"lautstaerke\","
 "\"description\":\"Aendert nur deine eigene Lautstaerke (0 bis 100) oder relativ, nie die von Radio, Lautsprecher oder Musik in einem Raum.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"wert\":{\"type\":\"integer\"},\"richtung\":{\"type\":\"string\",\"enum\":[\"lauter\",\"leiser\"]}}}},"
"{\"type\":\"function\",\"name\":\"einstellung\","
 "\"description\":\"Aendert eine Einstellung des Geraets dauerhaft. stimme: eine von alloy, ash, ballad, cedar, coral, echo, marin, sage, shimmer, verse (gilt ab dem naechsten Gespraech). "
 "persoenlichkeit: ein Satz, wie du sein sollst (ab dem naechsten Gespraech). ort: Stadt fuer Wetter und Suche. suche: an, zuruf oder aus. ruhe_bis: Stunde 0-23 fuer den Ruhemodus. rueckfrage: an oder aus (ohne Wake Word weiterreden). "
 "haltestellen: Heimat-Haltestellen fuer Abfahrten, mehrere mit Semikolon getrennt (hoechstens 3). heimatadresse: Strasse, Hausnummer und Ort, Start fuer verbindung. "
 "Tageslimit und Budget koennen nicht per Sprache geaendert werden.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"enum\":[\"stimme\",\"persoenlichkeit\",\"ort\",\"suche\",\"ruhe_bis\",\"rueckfrage\",\"haltestellen\",\"heimatadresse\"]},\"wert\":{\"type\":\"string\"}},\"required\":[\"name\",\"wert\"]}},"
"{\"type\":\"function\",\"name\":\"kurzbefehl\","
 "\"description\":\"Zeigt etwas stumm an und beendet das Gespraech. Nur aufrufen, wenn der Nutzer nichts als eines dieser Woerter sagt, zum Beispiel nur 'Skills', 'Status' oder 'Einkaufsliste'. Sag nichts dazu und frag nicht nach.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"anzeige\":{\"type\":\"string\",\"enum\":[\"bildergalerie\",\"abfahrten\",\"einkaufsliste\",\"todo\",\"termine\",\"wetter\",\"skills\",\"status\"]}},\"required\":[\"anzeige\"]}},"
"{\"type\":\"function\",\"name\":\"keine_frage\","
 "\"description\":\"Beendet das Gespraech still. Aufrufen, wenn das Gehoerte weder Frage noch Auftrag an dich ist: abgebrochener Satz, einzelnes Wort ohne erkennbaren Wunsch (der Name eines Skills ist ein Wunsch), Fernseher oder Leute, die miteinander reden. Sag dann nichts dazu.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"ruhe\","
 "\"description\":\"Schaltet Mikrofon und Wake Word aus, bis zu einer Stunde (Standard: morgen frueh). Danach endet das Gespraech.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"bis_stunde\":{\"type\":\"integer\",\"description\":\"0 bis 23\"}}}}"
"]";

static const char *TOOLS_JSON_EN =
"["
"{\"type\":\"function\",\"name\":\"zeige_an\","
 "\"description\":\"Shows something on the small black-and-white display (200x200 pixels). Use it when a display helps while listening.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"art\":{\"type\":\"string\",\"enum\":[\"text\",\"zahl\",\"liste\",\"tabelle\",\"balken\",\"qr\"],\"description\":\"text: short text; zahl: one big number with unit; liste: bullet points; tabelle: rows with columns; balken: small bar chart; qr: QR code for a link\"},"
  "\"titel\":{\"type\":\"string\",\"description\":\"Short heading, at most 16 characters\"},"
  "\"text\":{\"type\":\"string\",\"description\":\"Text (for text, for zahl as a subtitle) or content of the QR code\"},"
  "\"zahl\":{\"type\":\"string\",\"description\":\"The number as text, e.g. '42' or '3.14'\"},"
  "\"einheit\":{\"type\":\"string\"},"
  "\"eintraege\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"Bullet points, bar labels or table rows. Table row: columns separated by |, e.g. '1|Hertha|42', at most 7 columns and 10 rows, short texts. > at the start highlights the row, - alone is a divider\"},"
  "\"kopf\":{\"type\":\"string\",\"description\":\"tabelle only: header row, columns separated by |, optional\"},"
  "\"werte\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"description\":\"Bar values\"}"
 "},\"required\":[\"art\"]}},"
"{\"type\":\"function\",\"name\":\"bild\","
 "\"description\":\"Shows a photo from Wikipedia on the display (black and white). Good for well-known buildings, places, animals, plants, vehicles, artworks and famous people. Not for private persons.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"suchbegriff\":{\"type\":\"string\",\"description\":\"Title of the Wikipedia article in the user's language, e.g. 'Eiffel Tower'\"}},\"required\":[\"suchbegriff\"]}},"
"{\"type\":\"function\",\"name\":\"wetter\","
 "\"description\":\"Current weather and the next two days at the device's location. Also shows the weather on the display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"abfahrten\","
 "\"description\":\"Next bus and train departures at a stop, with real-time data where available. Without haltestelle: the home stops. Shows a departure board on the display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"haltestelle\":{\"type\":\"string\",\"description\":\"Name of the stop, with the city if outside the home town, e.g. 'Hamburg Dammtor'. Leave empty for the home stops.\"},"
  "\"linie\":{\"type\":\"string\",\"description\":\"Only this line, e.g. 'M4' or '255'. Otherwise omit.\"}"
 "}}},"
"{\"type\":\"function\",\"name\":\"verbindung\","
 "\"description\":\"Finds a door-to-door connection by bus and train, with walks and changes. For 'How do I get to ...?' or 'When do I have to leave?'. Shows it on the display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{"
  "\"nach\":{\"type\":\"string\",\"description\":\"Destination: stop, address or place, with the city if elsewhere. 'home' for the home address.\"},"
  "\"von\":{\"type\":\"string\",\"description\":\"Start. Omit for home, also for 'from here'.\"},"
  "\"zeit\":{\"type\":\"string\",\"description\":\"Local time YYYY-MM-DD HH:MM. Omit for now.\"},"
  "\"ankunft\":{\"type\":\"boolean\",\"description\":\"true if the user wants to arrive by that time\"}"
 "},\"required\":[\"nach\"]}},"
"{\"type\":\"function\",\"name\":\"merke\","
 "\"description\":\"Permanently remembers a piece of information about the user or their daily life.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"notiz\":{\"type\":\"string\"}},\"required\":[\"notiz\"]}},"
"{\"type\":\"function\",\"name\":\"vergiss\","
 "\"description\":\"Deletes remembered notes that contain the keyword.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"stichwort\":{\"type\":\"string\"}},\"required\":[\"stichwort\"]}},"
"{\"type\":\"function\",\"name\":\"timer\","
 "\"description\":\"Sets a timer. sekunden=0 cancels the running timer.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"sekunden\":{\"type\":\"integer\"},\"name\":{\"type\":\"string\",\"description\":\"e.g. 'Eggs', in the user's language\"}},\"required\":[\"sekunden\"]}},"
"{\"type\":\"function\",\"name\":\"erinnere\","
 "\"description\":\"Creates a reminder at a time. The device then rings and shows the text.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"zeit\":{\"type\":\"string\",\"description\":\"Local time in the format YYYY-MM-DD HH:MM\"},\"text\":{\"type\":\"string\"}},\"required\":[\"zeit\",\"text\"]}},"
"{\"type\":\"function\",\"name\":\"liste\","
 "\"description\":\"Shopping list (einkauf) and to-do list (todo). Both are also shown on the idle screen. Things to buy go on einkauf, tasks (\\\"I still have to ...\\\") on todo. Done or bought items are removed.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"liste\":{\"type\":\"string\",\"enum\":[\"einkauf\",\"todo\"],\"description\":\"einkauf: shopping list; todo: to-do list\"},\"aktion\":{\"type\":\"string\",\"enum\":[\"hinzufuegen\",\"entfernen\",\"anzeigen\",\"leeren\"],\"description\":\"hinzufuegen: add; entfernen: remove; anzeigen: show; leeren: clear\"},\"eintrag\":{\"type\":\"string\"}},\"required\":[\"liste\",\"aktion\"]}},"
"{\"type\":\"function\",\"name\":\"verbrauch\","
 "\"description\":\"Cost and number of questions today and this month, plus the battery level in percent (-1 = no battery). Also shows the cost on the display.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"lautstaerke\","
 "\"description\":\"Changes only your own volume (0 to 100) or relatively (lauter = louder, leiser = quieter), never that of a radio, a speaker or music in a room.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"wert\":{\"type\":\"integer\"},\"richtung\":{\"type\":\"string\",\"enum\":[\"lauter\",\"leiser\"]}}}},"
"{\"type\":\"function\",\"name\":\"einstellung\","
 "\"description\":\"Permanently changes a device setting. stimme (voice): one of alloy, ash, ballad, cedar, coral, echo, marin, sage, shimmer, verse (from the next conversation). "
 "persoenlichkeit (personality): one sentence describing how you should be (from the next conversation). ort: city for weather and search. suche (web search): an, zuruf (only on request) or aus. ruhe_bis: hour 0-23 for quiet mode. rueckfrage: an or aus (keep talking without the wake word). "
 "haltestellen: home stops for departures, several separated by semicolons (at most 3). heimatadresse: street, number and city, the start for verbindung. "
 "The daily limit, the budget and the language cannot be changed by voice.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"enum\":[\"stimme\",\"persoenlichkeit\",\"ort\",\"suche\",\"ruhe_bis\",\"rueckfrage\",\"haltestellen\",\"heimatadresse\"]},\"wert\":{\"type\":\"string\"}},\"required\":[\"name\",\"wert\"]}},"
"{\"type\":\"function\",\"name\":\"kurzbefehl\","
 "\"description\":\"Shows something silently and ends the conversation. Only call it when the user says nothing but one of these words, for example just 'Skills', 'Status' (status) or 'Shopping list' (einkaufsliste). Say nothing about it and don't ask back.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"anzeige\":{\"type\":\"string\",\"enum\":[\"bildergalerie\",\"abfahrten\",\"einkaufsliste\",\"todo\",\"termine\",\"wetter\",\"skills\",\"status\"]}},\"required\":[\"anzeige\"]}},"
"{\"type\":\"function\",\"name\":\"keine_frage\","
 "\"description\":\"Silently ends the conversation. Call it when what you heard is neither a question nor a request to you: a broken-off sentence, a single word without a recognisable wish (the name of a skill is a wish), a TV, or people talking to each other. Say nothing about it.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{}}},"
"{\"type\":\"function\",\"name\":\"ruhe\","
 "\"description\":\"Turns off the microphone and wake word until a given hour (default: tomorrow morning). The conversation then ends.\","
 "\"parameters\":{\"type\":\"object\",\"properties\":{\"bis_stunde\":{\"type\":\"integer\",\"description\":\"0 to 23\"}}}}"
"]";

static const char *voice_list(void);

// Von der Kindersicherung gesperrt?
static bool tool_blocked(const char *name)
{
    if (!g_cfg.kinder) return false;
    if (!strcmp(name, "einstellung")) return true;
    if (!strcmp(name, "suche")) return !strcasecmp(config_search_mode(), "aus");
    if (!strcmp(name, "bild")) return !config_photos_allowed();
    return false;
}

cJSON *tools_definitions(void)
{
    cJSON *t = cJSON_Parse(M(TOOLS_JSON_DE, TOOLS_JSON_EN));
    if (!t) { ESP_LOGE(TAG, "Werkzeug-JSON fehlerhaft"); return NULL; }
    // Stimmen des gewaehlten Anbieters in die Beschreibung von "einstellung"
    cJSON *it;
    cJSON_ArrayForEach(it, t) {
        cJSON *n = cJSON_GetObjectItem(it, "name"), *d = cJSON_GetObjectItem(it, "description");
        if (!cJSON_IsString(n) || strcmp(n->valuestring, "einstellung") || !cJSON_IsString(d)) continue;
        static const char OLD[] = "alloy, ash, ballad, cedar, coral, echo, marin, sage, shimmer, verse";
        char *pos = strstr(d->valuestring, OLD);
        if (!pos) break;
        size_t cap = strlen(d->valuestring) + 500;
        char *nd = malloc(cap);
        if (!nd) break;
        snprintf(nd, cap, "%.*s%s%s", (int)(pos - d->valuestring), d->valuestring, voice_list(), pos + strlen(OLD));
        cJSON_ReplaceItemInObject(it, "description", cJSON_CreateString(nd));
        free(nd);
        break;
    }
    // Todo-Listen pro Person
    cJSON_ArrayForEach(it, t) {
        const cJSON *n = cJSON_GetObjectItem(it, "name");
        if (cJSON_IsString(n) && !strcmp(n->valuestring, "liste")) { todo_extend_tool(it); break; }
    }
    // Websuche je nach Einstellung SUCHE: an, zuruf oder aus (Gemini hat die Google-Suche eingebaut)
    if (strcasecmp(config_search_mode(), "aus") && config_provider() != PROV_GEMINI) {
        bool zuruf = !strcasecmp(config_search_mode(), "zuruf");
        cJSON *s = cJSON_CreateObject();
        cJSON_AddStringToObject(s, "type", "function");
        cJSON_AddStringToObject(s, "name", "suche");
        cJSON_AddStringToObject(s, "description", zuruf ?
            M("Sucht im Internet. Nur benutzen, wenn der Nutzer ausdruecklich darum bittet, im Internet nachzuschauen.",
              "Searches the internet. Only use it when the user explicitly asks you to look something up online.") :
            M("Sucht im Internet nach aktuellen oder sehr konkreten Informationen: Nachrichten, Oeffnungszeiten, Preise, "
              "Termine, Ergebnisse oder Angaben zu bestimmten Orten, Schulen, Firmen und Personen. "
              "Nicht fuer Allgemeinwissen, das du sicher weisst.",
              "Searches the internet for current or very specific information: news, opening hours, prices, "
              "dates, results or details about particular places, schools, companies and people. "
              "Not for general knowledge you are sure about."));
        cJSON *p = cJSON_AddObjectToObject(s, "parameters");
        cJSON_AddStringToObject(p, "type", "object");
        cJSON *props = cJSON_AddObjectToObject(p, "properties");
        cJSON *q = cJSON_AddObjectToObject(props, "anfrage");
        cJSON_AddStringToObject(q, "type", "string");
        cJSON_AddStringToObject(q, "description", M("Vollstaendige Suchfrage auf Deutsch, mit Ort, falls wichtig", "Complete search query, including the place if relevant"));
        cJSON *req = cJSON_AddArrayToObject(p, "required");
        cJSON_AddItemToArray(req, cJSON_CreateString("anfrage"));
        cJSON_AddItemToArray(t, s);
    }
    // Kindersicherung: gesperrte Werkzeuge kennt das Modell gar nicht erst
    for (int i = cJSON_GetArraySize(t) - 1; i >= 0; i--) {
        const cJSON *n = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(t, i), "name");
        if (cJSON_IsString(n) && tool_blocked(n->valuestring)) cJSON_DeleteItemFromArray(t, i);
    }
    // Skills aus dem Speicher als eigenes Werkzeug
    cJSON *sk = skills_tool();
    if (sk) cJSON_AddItemToArray(t, sk);
    // Kalender nur, wenn welche eingetragen sind
    cJSON *ct = cal_tool();
    if (ct) cJSON_AddItemToArray(t, ct);
    // Smart Home nur, wenn Home Assistant eingetragen ist
    cJSON *ht = home_tool();
    if (ht) cJSON_AddItemToArray(t, ht);
    // Eigene Bilder nur, wenn welche hochgeladen sind
    cJSON *pt = pics_tool();
    if (pt) cJSON_AddItemToArray(t, pt);
    // MP3s nur, wenn eine Karte mit welchen steckt
    cJSON *mt = mp3_tool();
    if (mt) cJSON_AddItemToArray(t, mt);
    return t;
}

// ---- Hilfen -----------------------------------------------------------------
static const char *str(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

static int integer(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valueint : def;
}

static char *dupf(const char *fmt, const char *a)
{
    int n = snprintf(NULL, 0, fmt, a) + 1;
    char *s = malloc(n);
    snprintf(s, n, fmt, a);
    return s;
}

// ---- Timer, Erinnerungen, Ruhe ------------------------------------------------
static time_t s_timer_end = 0;
static int s_timer_total = 0;
static char s_timer_name[40];
static bool s_alarm = false;
static time_t s_alarm_since = 0;
static time_t s_quiet_until = 0;
static int s_quiet_hour = 7;

static bool s_timer_hidden = false;   // Timer laeuft weiter, Anzeige zeigt Startbildschirm
bool tools_timer_active(void) { return s_timer_end != 0; }
bool tools_timer_visible(void) { return s_timer_end != 0 && !s_timer_hidden; }
void tools_timer_hide(void) { s_timer_hidden = true; }
int tools_timer_left(void) { return s_timer_end ? (int)(s_timer_end - time(NULL)) : -1; }
bool tools_alarm_active(void) { return s_alarm; }
void tools_alarm_dismiss(void) { s_alarm = false; audio_stop(); }

static void quiet_save(void)
{
    nvs_handle_t h;
    if (nvs_open("state", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i64(h, "quiet", (int64_t)s_quiet_until);
        nvs_commit(h);
        nvs_close(h);
    }
}

bool tools_quiet_active(void)
{
    static bool loaded = false;
    if (!loaded) {
        nvs_handle_t h;
        int64_t q = 0;
        if (nvs_open("state", NVS_READONLY, &h) == ESP_OK) { nvs_get_i64(h, "quiet", &q); nvs_close(h); }
        s_quiet_until = (time_t)q;
        loaded = true;
    }
    return s_quiet_until && time(NULL) < s_quiet_until;
}

int tools_quiet_until_hour(void) { return s_quiet_hour; }
void tools_quiet_clear(void) { s_quiet_until = 0; quiet_save(); }

static time_t quiet_until_for(int hour)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    t.tm_hour = hour; t.tm_min = 0; t.tm_sec = 0; t.tm_isdst = -1;
    time_t until = mktime(&t);
    if (until <= now) until += 24 * 3600;
    return until;
}

void tools_quiet_set(int hour)
{
    if (hour < 0 || hour > 23) hour = g_cfg.ruhe_bis_stunde;
    s_quiet_until = quiet_until_for(hour);
    s_quiet_hour = hour;
    quiet_save();
}

static void check_reminders(void)
{
    char *txt = storage_read("erinnerungen.txt", NULL);
    if (!txt) return;
    time_t now = time(NULL);
    size_t cap = strlen(txt) + 1;
    char *keep = calloc(1, cap);
    bool fired = false;
    char *save = NULL;
    for (char *l = strtok_r(txt, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        char *bar = strchr(l, '|');
        if (!bar) continue;
        time_t when = (time_t)atoll(l);
        if (!fired && when <= now) {
            fired = true;
            s_alarm = true;
            s_alarm_since = now;
            mp3_pause();         // die Geschichte wartet
            ui_show_alarm(T("Erinnerung", "Reminder", "Recordatorio", "Rappel", "Promemoria"), bar + 1);
            audio_tone(TONE_ALARM);
            continue;
        }
        strcat(keep, l);
        strcat(keep, "\n");
    }
    if (fired) storage_write("erinnerungen.txt", keep);
    free(keep);
    free(txt);
}

bool tools_tick(bool session_active)
{
    time_t now = time(NULL);
    static time_t last_draw = 0, last_rem = 0;
    if (s_timer_end) {
        int left = (int)(s_timer_end - now);
        if (left <= 0) {
            s_timer_end = 0;
            s_alarm = true;
            s_alarm_since = now;
            mp3_pause();
            ui_show_alarm(T("Timer", "Timer", "Temporizador", "Minuteur", "Timer"), s_timer_name[0] ? s_timer_name : T("Die Zeit ist um!", "Time’s up!", "¡Se acabó el tiempo!", "C’est l’heure !", "Tempo scaduto!"));
            audio_tone(TONE_ALARM);
        } else if (!session_active && !s_timer_hidden) {
            int step = left <= 60 ? 1 : 10;
            if (now - last_draw >= step) {
                ui_show_timer(s_timer_name, left, s_timer_total);
                last_draw = now;
            }
        }
    }
    if (!session_active && now - last_rem >= 20) {
        last_rem = now;
        check_reminders();
    }
    if (s_alarm && now - s_alarm_since > 30) s_alarm = false;   // nach 30 s still
    if (s_alarm && !audio_is_playing() && now - s_alarm_since < 30 && (now - s_alarm_since) % 6 == 0)
        audio_tone(TONE_ALARM);
    if (s_quiet_until && now >= s_quiet_until) tools_quiet_clear();
    return s_alarm;
}

// ---- Ausfuehrung ------------------------------------------------------------
// Skill mit Suchauftrag: suchen und das Ergebnis direkt als Tabelle zeigen. Die Sprach-KI
// bekommt die Zeilen nur noch zum Vorlesen, sie kann an der Anzeige nichts mehr verdrehen.
static int64_t s_table_shown;

static char *t_skill_search(const char *order, bool *widget)
{
    if (!strcasecmp(config_search_mode(), "aus"))
        return strdup(M("{\"ok\":false,\"fehler\":\"Dieser Skill braucht die Websuche, und die ist ausgeschaltet.\"}",
                        "{\"ok\":false,\"error\":\"This skill needs web search, and it is switched off.\"}"));
    static EXT_RAM_BSS_ATTR char answer[3000];
    static EXT_RAM_BSS_ATTR table_t t;
    static EXT_RAM_BSS_ATTR char hint[200];
    ui_face(FACE_THINKING, T("Ich schaue nach…", "Let me check…", "Voy a mirar…", "Je regarde…", "Controllo…"));
    bool ok = search_table(order, answer, sizeof(answer));
    size_t l = strcspn(order, "\r\n");
    snprintf(hint, sizeof(hint), "%.*s", (int)(l < sizeof(hint) ? l : sizeof(hint) - 1), order);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", ok);
    if (!ok) {
        cJSON_AddStringToObject(o, M("fehler", "error"), answer);
    } else if (table_parse(answer, hint, &t)) {
        const char *rows[TABLE_ROWS];
        for (int i = 0; i < t.n; i++) rows[i] = t.row[i];
        ui_show_table(t.title, t.head, rows, t.n);
        *widget = true;
        s_table_shown = esp_timer_get_time();
        cJSON_AddStringToObject(o, M("titel", "title"), t.title);
        cJSON *arr = cJSON_AddArrayToObject(o, M("tabelle", "table"));
        for (int i = 0; i < t.n; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(t.row[i]));
        if (t.say[0]) cJSON_AddStringToObject(o, M("sagen", "say"), t.say);
        char note[640];
        snprintf(note, sizeof(note), "%s%s",
            t.say[0] ? M("Sag jetzt genau den Text aus \"sagen\" und sonst nichts. ", "Now say exactly the text in \"say\" and nothing else. ")
                     : M("Sag jetzt in höchstens zwei kurzen Sätzen das Wichtigste mit den Namen und Zahlen aus der Tabelle, vor allem aus der Zeile mit > "
                         "und den Zeilen nach dem Strich. ",
                         "Now say the essentials in at most two short sentences with the names and numbers from the table, above all from the row with > "
                         "and the rows after the divider. "),
            M("Die Tabelle steht schon auf dem Display: Beschreib sie nicht und ruf weder zeige_an noch suche auf. "
              "Bittet später jemand darum, lies die Zeilen in kurzen Sätzen vor.",
              "The table is already on the display: don't describe it and call neither zeige_an nor suche. "
              "If someone asks for it later, read the rows aloud in short sentences."));
        cJSON_AddStringToObject(o, M("hinweis", "note"), note);
    } else {
        cJSON_AddStringToObject(o, M("ergebnis", "result"), answer);
    }
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

// Stundenplan-Skill: Tabelle und Satz sind fertig, das Modell liest nur vor. NULL = anderer Skill
static char *t_skill_timetable(const char *id, const char *day, bool *widget)
{
    static EXT_RAM_BSS_ATTR table_t t;
    if (!skills_timetable(id, day, NULL)) return NULL;
    ui_face(FACE_THINKING, T("Ich schaue nach…", "Let me check…", "Voy a mirar…", "Je regarde…", "Controllo…"));
    skills_timetable(id, day, &t);
    if (t.n) {
        const char *rows[TABLE_ROWS];
        for (int i = 0; i < t.n; i++) rows[i] = t.row[i];
        ui_show_table(t.title, t.head, rows, t.n);
    } else ui_show_text(t.title, t.say);
    *widget = true;
    s_table_shown = esp_timer_get_time();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddStringToObject(o, M("titel", "title"), t.title);
    cJSON *arr = cJSON_AddArrayToObject(o, M("tabelle", "table"));
    for (int i = 0; i < t.n; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(t.row[i]));
    cJSON_AddStringToObject(o, M("sagen", "say"), t.say);
    cJSON_AddStringToObject(o, M("hinweis", "note"), M(
        "Sag jetzt genau den Text aus \"sagen\" und sonst nichts. Er ist geprüft, rechne und vergleiche nichts selbst. "
        "Die Tabelle steht schon auf dem Display: Ruf weder zeige_an noch termine auf. "
        "Fragt danach jemand nach einer einzelnen Stunde dieses Tages, nimm die Tabelle. Bei einem anderen Tag ruf skill mit diesem Tag neu auf.",
        "Now say exactly the text in \"say\" and nothing else. It has been checked, don't calculate or compare anything yourself. "
        "The table is already on the display: call neither zeige_an nor termine. "
        "If someone then asks about a single lesson of this day, use the table. For another day call skill again with that day."));
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

static char *t_zeige_an(const cJSON *a, bool *widget)
{
    if (s_table_shown && esp_timer_get_time() - s_table_shown < 10 * 1000000LL) {
        *widget = true;
        return strdup(M("{\"ok\":true,\"hinweis\":\"Die Tabelle steht schon da.\"}", "{\"ok\":true,\"note\":\"The table is already shown.\"}"));
    }
    const char *art = str(a, "art"), *titel = str(a, "titel"), *text = str(a, "text");
    const cJSON *eintraege = cJSON_GetObjectItemCaseSensitive(a, "eintraege");
    const cJSON *werte = cJSON_GetObjectItemCaseSensitive(a, "werte");
    *widget = true;
    if (!strcmp(art, "zahl")) {
        ui_show_number(titel, str(a, "zahl"), str(a, "einheit"), text);
    } else if (!strcmp(art, "liste") || !strcmp(art, "balken") || !strcmp(art, "tabelle")) {
        int n = cJSON_GetArraySize(eintraege);
        if (n > 12) n = 12;
        const char *items[12];
        float vals[12];
        for (int i = 0; i < n; i++) {
            const cJSON *e = cJSON_GetArrayItem(eintraege, i);
            items[i] = cJSON_IsString(e) ? e->valuestring : "";
            const cJSON *v = cJSON_GetArrayItem(werte, i);
            vals[i] = cJSON_IsNumber(v) ? (float)v->valuedouble : 0;
        }
        // Die KI sagt manchmal "liste", schickt aber Tabellenzeilen
        int piped = 0;
        for (int i = 0; i < n; i++) piped += strchr(items[i], '|') != NULL;
        if (!strcmp(art, "liste") && piped >= 2) art = "tabelle";
        if (!strcmp(art, "liste")) ui_show_list(titel, items, n);
        else if (!strcmp(art, "tabelle")) ui_show_table(titel, str(a, "kopf"), items, n);
        else ui_show_bars(titel, items, vals, n);
    } else if (!strcmp(art, "qr")) {
        ui_show_qr(titel, text);
    } else {
        ui_show_text(titel, text);
    }
    return strdup(M("{\"ok\":true,\"hinweis\":\"Wird angezeigt.\"}", "{\"ok\":true,\"note\":\"Shown.\"}"));
}

static char *t_liste(const cJSON *a, bool *widget)
{
    const char *aktion = str(a, "aktion"), *eintrag = str(a, "eintrag");
    if (!strcmp(str(a, "liste"), "todo")) {
        int who;
        char *res = todo_run(aktion, str(a, "person"), eintrag, &who);
        if (!ui_show_todo(who)) ui_show_list(LIST_TODO_TXT, NULL, 0);
        *widget = true;
        return res;
    }
    const char *file = LIST_SHOP_FILE;
    if (!strcmp(aktion, "hinzufuegen") && eintrag[0]) storage_append_line(file, eintrag);
    else if (!strcmp(aktion, "entfernen") && eintrag[0]) storage_remove_lines(file, eintrag);
    else if (!strcmp(aktion, "leeren")) storage_write(file, "");
    char *txt = storage_read(file, NULL);
    // Liste auch anzeigen
    enum { ITEMS = 100 };
    const char *items[ITEMS];
    int n = 0;
    char *copy = txt ? strdup(txt) : NULL;
    char *save = NULL;
    for (char *l = copy ? strtok_r(copy, "\n", &save) : NULL; l && n < ITEMS; l = strtok_r(NULL, "\n", &save))
        if (l[0]) items[n++] = l;
    if (!ui_show_sheet(SHEET_SHOP)) ui_show_list(LIST_SHOP_TXT, NULL, 0);
    *widget = true;
    char *out = dupf("{\"liste\":\"%s\"}", n ? "" : M("leer", "empty"));
    if (n) {
        free(out);
        cJSON *o = cJSON_CreateObject();
        cJSON *arr = cJSON_AddArrayToObject(o, "liste");
        for (int i = 0; i < n; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(items[i]));
        out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
    }
    free(copy);
    free(txt);
    return out;
}

// Stimmen je Anbieter: Paare (Name, gespeicherter Wert)
static const char *const OPENAI_VOICES[] = { "alloy", "alloy", "ash", "ash", "ballad", "ballad", "cedar", "cedar",
    "coral", "coral", "echo", "echo", "marin", "marin", "sage", "sage", "shimmer", "shimmer", "verse", "verse", NULL };
static const char *const GEMINI_VOICES[] = { "zephyr", "Zephyr", "kore", "Kore", "orus", "Orus", "autonoe", "Autonoe",
    "umbriel", "Umbriel", "erinome", "Erinome", "laomedeia", "Laomedeia", "schedar", "Schedar", "achird", "Achird",
    "sadachbia", "Sadachbia", "puck", "Puck", "fenrir", "Fenrir", "aoede", "Aoede", "enceladus", "Enceladus",
    "algieba", "Algieba", "algenib", "Algenib", "achernar", "Achernar", "gacrux", "Gacrux",
    "zubenelgenubi", "Zubenelgenubi", "sadaltager", "Sadaltager", "charon", "Charon", "leda", "Leda",
    "callirrhoe", "Callirrhoe", "iapetus", "Iapetus", "despina", "Despina", "rasalgethi", "Rasalgethi",
    "alnilam", "Alnilam", "pulcherrima", "Pulcherrima", "vindemiatrix", "Vindemiatrix", "sulafat", "Sulafat", NULL };
// Voxtral-Standardstimmen je Sprache (docs.mistral.ai)
static const char *const MISTRAL_DE[] = { "heidi", "voice_481", NULL };
static const char *const MISTRAL_EN[] = { "sheila", "voice_478", "margaret", "voice_447", "rob", "voice_485", "james", "voice_3150",
    "mary", "voice_1787", "sky", "voice_1786", "david", "voice_1788", "harriet", "voice_590", "fred", "voice_591",
    "hugo", "voice_3149", "howard", "voice_3147", NULL };
static const char *const MISTRAL_ES[] = { "elena", "voice_483", NULL };
static const char *const MISTRAL_FR[] = { "marie", "voice_592", "manon", "voice_3137", "lea", "voice_589", "camille", "voice_3141", NULL };
static const char *const MISTRAL_IT[] = { "lorenzo", "voice_482", NULL };
static const char *const *mistral_voices(void)
{
    static const char *const *const ALL[LANG_COUNT] = { MISTRAL_DE, MISTRAL_EN, MISTRAL_ES, MISTRAL_FR, MISTRAL_IT };
    return ALL[lang()];
}

// Namen der Stimmen des gewaehlten Anbieters, mit Komma getrennt
static const char *voice_list(void)
{
    if (config_provider() == PROV_OWN) return "";
    static char buf[400];
    provider_t pv = config_provider();
    const char *const *V = pv == PROV_GEMINI ? GEMINI_VOICES : pv == PROV_MISTRAL ? mistral_voices() : OPENAI_VOICES;
    int n = 0;
    buf[0] = 0;
    for (int i = 0; V[i] && n < (int)sizeof(buf) - 20; i += 2) n += snprintf(buf + n, sizeof(buf) - n, "%s%s", i ? ", " : "", V[i]);
    return buf;
}

static char *t_einstellung(const cJSON *a)
{
    const char *name = str(a, "name"), *wert = str(a, "wert");
    char buf[300];
    if (!strcmp(name, "stimme")) {
        char low[32];
        int i = 0;
        for (; wert[i] && i < (int)sizeof(low) - 1; i++) low[i] = (wert[i] >= 'A' && wert[i] <= 'Z') ? wert[i] + 32 : wert[i];
        low[i] = 0;
        provider_t pv = config_provider();
        if (pv == PROV_OWN) return strdup(M("{\"fehler\":\"Die Stimme laesst sich nur auf der Einrichtungsseite aendern\"}", "{\"error\":\"The voice can only be changed on the setup page\"}"));
        const char *const *V = pv == PROV_GEMINI ? GEMINI_VOICES : pv == PROV_MISTRAL ? mistral_voices() : OPENAI_VOICES;
        const char *key = pv == PROV_GEMINI ? "GEMINI_STIMME" : pv == PROV_MISTRAL ? "MISTRAL_STIMME" : "STIMME";
        const char *val = NULL;
        for (i = 0; V[i]; i += 2) if (!strcasecmp(low, V[i])) { val = V[i + 1]; break; }
        if (!val && pv == PROV_MISTRAL && !strncmp(low, "voice_", 6)) val = low;   // Stimmen-ID direkt
        if (!val) {
            snprintf(buf, sizeof(buf), M("{\"fehler\":\"unbekannte Stimme\",\"erlaubt\":\"%s\"}", "{\"error\":\"unknown voice\",\"allowed\":\"%s\"}"), voice_list());
            return strdup(buf);
        }
        bool ok = config_set(key, val);
        snprintf(buf, sizeof(buf), M("{\"ok\":%s,\"stimme\":\"%s\",\"hinweis\":\"Gilt ab dem naechsten Gespraech.\"}", "{\"ok\":%s,\"voice\":\"%s\",\"note\":\"Applies from the next conversation.\"}"), ok ? "true" : "false", val);
    } else if (!strcmp(name, "persoenlichkeit")) {
        if (strlen(wert) < 5) return strdup(M("{\"fehler\":\"zu kurz\"}", "{\"error\":\"too short\"}"));
        bool ok = config_set("PERSOENLICHKEIT", wert);
        snprintf(buf, sizeof(buf), "{\"ok\":%s,\"hinweis\":\"Gilt ab dem naechsten Gespraech.\"}", ok ? "true" : "false");
    } else if (!strcmp(name, "ort")) {
        float lat, lon;
        char found[64];
        if (!weather_geocode(wert, &lat, &lon, found, sizeof(found)))
            return strdup(M("{\"fehler\":\"Ort nicht gefunden\"}", "{\"error\":\"place not found\"}"));
        char v[24];
        bool ok = config_set("ORT", found);
        snprintf(v, sizeof(v), "%.4f", lat); ok &= config_set("ORT_LAT", v);
        snprintf(v, sizeof(v), "%.4f", lon); ok &= config_set("ORT_LON", v);
        snprintf(buf, sizeof(buf), "{\"ok\":%s,\"ort\":\"%s\"}", ok ? "true" : "false", found);
    } else if (!strcmp(name, "suche")) {
        if (strcasecmp(wert, "an") && strcasecmp(wert, "zuruf") && strcasecmp(wert, "aus"))
            return strdup(M("{\"fehler\":\"erlaubt: an, zuruf, aus\"}", "{\"error\":\"allowed: an, zuruf, aus\"}"));
        bool ok = config_set("SUCHE", wert);
        snprintf(buf, sizeof(buf), "{\"ok\":%s,\"hinweis\":\"Gilt ab dem naechsten Gespraech.\"}", ok ? "true" : "false");
    } else if (!strcmp(name, "rueckfrage")) {
        bool an = strcasecmp(wert, "aus") && strcasecmp(wert, "nein");
        bool ok = config_set("RUECKFRAGE", an ? "an" : "aus");
        snprintf(buf, sizeof(buf), "{\"ok\":%s,\"rueckfrage\":\"%s\"}", ok ? "true" : "false", an ? "an" : "aus");
    } else if (!strcmp(name, "haltestellen")) {
        if (strlen(wert) < 3) return strdup(M("{\"fehler\":\"zu kurz\"}", "{\"error\":\"too short\"}"));
        bool ok = config_set("HALTESTELLEN", wert);
        snprintf(buf, sizeof(buf), "{\"ok\":%s}", ok ? "true" : "false");
    } else if (!strcmp(name, "heimatadresse")) {
        float lat, lon;
        char found[64], la[16], lo[16];
        if (strlen(wert) < 5 || !transit_geocode(wert, &lat, &lon, found, sizeof(found)))
            return strdup(M("{\"fehler\":\"Adresse nicht gefunden. Frag nach Strasse, Hausnummer und Ort.\"}", "{\"error\":\"address not found. Ask for street, number and city.\"}"));
        snprintf(la, sizeof(la), "%.5f", lat);
        snprintf(lo, sizeof(lo), "%.5f", lon);
        const char *k[] = { "HEIM_ADRESSE", "HEIM_LAT", "HEIM_LON" }, *v[] = { wert, la, lo };
        bool ok = config_set_many(k, v, 3);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddBoolToObject(o, "ok", ok);
        cJSON_AddStringToObject(o, M("gefunden", "found"), found);
        char *out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        return out;
    } else if (!strcmp(name, "ruhe_bis")) {
        int h = atoi(wert);
        if (h < 0 || h > 23) return strdup(M("{\"fehler\":\"Stunde 0 bis 23\"}", "{\"error\":\"hour 0 to 23\"}"));
        char v[8];
        snprintf(v, sizeof(v), "%d", h);
        bool ok = config_set("RUHE_BIS", v);
        snprintf(buf, sizeof(buf), "{\"ok\":%s}", ok ? "true" : "false");
    } else {
        return strdup(M("{\"fehler\":\"Diese Einstellung geht nicht per Sprache.\"}", "{\"error\":\"This setting cannot be changed by voice.\"}"));
    }
    return strdup(buf);
}

static char *t_erinnere(const cJSON *a)
{
    struct tm t = {0};
    int y, mo, d, h, mi;
    if (sscanf(str(a, "zeit"), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5)
        return strdup(M("{\"ok\":false,\"fehler\":\"Zeitformat JJJJ-MM-TT HH:MM\"}", "{\"ok\":false,\"error\":\"time format YYYY-MM-DD HH:MM\"}"));
    t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_isdst = -1;
    time_t when = mktime(&t);
    if (when <= time(NULL)) return strdup(M("{\"ok\":false,\"fehler\":\"Zeitpunkt liegt in der Vergangenheit\"}", "{\"ok\":false,\"error\":\"time is in the past\"}"));
    char line[300];
    snprintf(line, sizeof(line), "%lld|%s", (long long)when, str(a, "text"));
    storage_append_line("erinnerungen.txt", line);
    return strdup("{\"ok\":true}");
}

// ---- Abfahrten ----------------------------------------------------------------
static EXT_RAM_BSS_ATTR dep_board_t s_dep_boards[3];   // PSRAM: interner RAM ist knapp

// Holt die Tafeln (Heimat-Haltestellen, wenn stop leer). Rueckgabe: Zahl der
// Tafeln, 0 bei Fehler (err) oder -1, wenn keine Heimat-Haltestelle eingestellt ist.
static int fetch_boards(const char *stop, const char *line, dep_board_t *b, char *err, int err_len)
{
    char names[3][64];
    int n = 0;
    bool home = !stop[0];
    if (home) {
        // HALTESTELLEN=Alexanderplatz; Hackescher Markt
        const char *p = g_cfg.haltestellen;
        while (*p && n < 3) {
            while (*p == ' ' || *p == ';') p++;
            const char *e = strchr(p, ';');
            int len = e ? e - p : (int)strlen(p);
            while (len > 0 && p[len - 1] == ' ') len--;
            if (len > 0) snprintf(names[n++], sizeof(names[0]), "%.*s", len, p);
            p += e ? e - p : (int)strlen(p);
        }
        if (!n) return -1;
    } else {
        snprintf(names[n++], sizeof(names[0]), "%s", stop);
    }
    int ok = 0, with_deps = 0;
    for (int i = 0; i < n; i++) {
        // immer volle Tafel holen: faehrt eine Bahn ab, rueckt die naechste nach
        if (transit_departures(names[i], home, line, DEP_ROWS, &b[ok], err, err_len)) {
            if (b[ok].n) with_deps++;
            ok++;
        }
    }
    // Mit Linienfilter: Haltestellen ohne diese Linie weglassen
    if (with_deps && with_deps < ok) {
        int k = 0;
        for (int i = 0; i < ok; i++) if (b[i].n) b[k++] = b[i];
        ok = k;
    }
    return ok;
}

static char *t_abfahrten(const cJSON *a, bool *widget)
{
    const char *stop = str(a, "haltestelle"), *line = str(a, "linie");
    dep_board_t *b = s_dep_boards;
    char err[128] = "";
    int ok = fetch_boards(stop, line, b, err, sizeof(err));
    if (ok < 0) return strdup(M("{\"fehler\":\"Keine Heimat-Haltestelle eingestellt. Frag nach der Haltestelle; festlegen geht mit einstellung haltestellen.\"}", "{\"error\":\"No home stop set. Ask for the stop; it can be saved with einstellung haltestellen.\"}"));
    if (!ok) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "fehler", err);
        char *out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        return out;
    }
    ui_set_departures_query(stop, line);
    ui_show_departures(b, ok);
    *widget = true;

    int rows = ok == 1 ? DEP_ROWS : ok == 2 ? 4 : 2;   // so viele, wie auf dem Display stehen
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, "abfahrten");
    char txt[900];
    for (int i = 0; i < ok; i++) {
        transit_describe(&b[i], rows, txt, sizeof(txt));
        cJSON_AddItemToArray(arr, cJSON_CreateString(txt));
    }
    cJSON_AddStringToObject(o, "hinweis", M("Die Abfahrtstafel steht schon auf dem Display. Rufe NICHT zeige_an auf, sonst verschwindet sie. Nenne nur die naechsten ein bis drei passenden Abfahrten, kurz, mit Minuten.", "The departure board is already on the display. Do NOT call zeige_an, or it disappears. Name only the next one to three matching departures, briefly, in minutes."));
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

static char *t_verbindung(const cJSON *a, bool *widget)
{
    static EXT_RAM_BSS_ATTR route_t r;
    static EXT_RAM_BSS_ATTR char txt[2400];
    const char *from = str(a, "von"), *to = str(a, "nach"), *zeit = str(a, "zeit");
    time_t when = 0;
    int y, mo, d, h, mi;
    if (sscanf(zeit, "%d-%d-%d%*[ T]%d:%d", &y, &mo, &d, &h, &mi) == 5) {
        struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_isdst = -1 };
        when = mktime(&t);
    }
    char err[160];
    cJSON *o = cJSON_CreateObject();
    if (!from[0] && !transit_has_home()) {
        cJSON_AddStringToObject(o, M("fehler", "error"), M("Keine Heimatadresse eingestellt. Frag, wo es losgeht. Festlegen geht auf der Einrichtungsseite oder mit einstellung heimatadresse.",
            "No home address set. Ask where to start. It can be saved on the setup page or with einstellung heimatadresse."));
    } else if (!transit_route(from, to, when, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(a, "ankunft")), &r, err, sizeof(err))) {
        cJSON_AddStringToObject(o, M("fehler", "error"), err);
    } else {
        ui_show_route(&r);
        *widget = true;
        transit_describe_route(&r, txt, sizeof(txt));
        cJSON_AddStringToObject(o, M("verbindungen", "connections"), txt);
        cJSON_AddStringToObject(o, M("hinweis", "note"), M("Die erste Verbindung steht schon auf dem Display, ruf NICHT zeige_an auf. Sag nur kurz: wann los, welche Linie von welcher Haltestelle, wo umsteigen, wann da.",
            "The first connection is already on the display, do NOT call zeige_an. Only say briefly: when to leave, which line from which stop, where to change, when they arrive."));
    }
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

bool tools_replay_departures(const char *stop, const char *line)
{
    ui_face(FACE_THINKING, TIMETABLE_TXT);
    dep_board_t *b = s_dep_boards;
    char err[128] = "";
    int ok = fetch_boards(stop, line, b, err, sizeof(err));
    if (ok <= 0) {
        ESP_LOGW(TAG, "Abfahrten neu laden: %s", err);
        ui_error(T("Der Fahrplan ist gerade nicht erreichbar.", "The timetable is unavailable right now.", "El horario no está disponible ahora.", "Les horaires sont indisponibles pour le moment.", "L’orario non è raggiungibile al momento."));
        return true;
    }
    ui_set_departures_query(stop, line);
    ui_show_departures(b, ok);
    return true;
}

// Das Modell hat keine Frage erkannt: Gespraech ohne Antwort beenden
static volatile bool s_no_question;
void tools_session_begin(void) { s_no_question = false; }
bool tools_no_question(void) { return s_no_question; }

char *tools_execute(const char *name, const char *args_json, bool *end_session, bool *widget)
{
    // Die Adresse gehoert nicht ins Log, das wird auch mal weitergegeben
    bool priv = args_json && strstr(args_json, "heimatadresse");
    ESP_LOGI(TAG, "Werkzeug %s(%s)", name, priv ? "heimatadresse" : args_json ? args_json : "");
    cJSON *a = cJSON_Parse(args_json && args_json[0] ? args_json : "{}");
    if (!a) a = cJSON_CreateObject();
    char *out = NULL;

    if (tool_blocked(name)) {
        // Auch wenn das Modell es trotzdem versucht (z. B. in einem laufenden Gespraech)
        out = strdup(M("{\"fehler\":\"Durch die Kindersicherung gesperrt. Das aendern nur die Eltern auf der Einrichtungsseite.\"}",
                       "{\"error\":\"Blocked by parental controls. Only the parents can change this on the setup page.\"}"));
    } else if ((!strcmp(name, "lautstaerke") || !strcmp(name, "abspielen")) && (out = home_instead(memory_heard(), str(a, "titel")))) {
        // Das Radio war gemeint: nichts verstellen, das Modell nimmt mit dem Hinweis das richtige Werkzeug
        ESP_LOGI(TAG, "Gemeint ist ein Geraet in der Wohnung, nicht %s", name);
    } else if (!strcmp(name, "zeige_an")) {
        out = t_zeige_an(a, widget);
    } else if (!strcmp(name, "wetter")) {
        wx_t w;
        char summary[400];
        if (weather_fetch(&w, summary, sizeof(summary))) {
            ui_show_weather(&w);
            *widget = true;
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "wetter", summary);
            out = cJSON_PrintUnformatted(o);
            cJSON_Delete(o);
        } else {
            out = strdup(M("{\"fehler\":\"Wetterdienst nicht erreichbar\"}", "{\"error\":\"weather service unreachable\"}"));
        }
    } else if (!strcmp(name, "merke")) {
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        char line[400];
        snprintf(line, sizeof(line), M("- %s (gemerkt am %02d.%02d.%04d)", "- %s (noted on %02d.%02d.%04d)"), str(a, "notiz"), t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
        out = strdup(storage_append_line("gedaechtnis.txt", line) ? "{\"ok\":true}" : M("{\"ok\":false,\"fehler\":\"Speicher nicht verfuegbar\"}", "{\"ok\":false,\"error\":\"storage unavailable\"}"));
    } else if (!strcmp(name, "vergiss")) {
        int n = storage_remove_lines("gedaechtnis.txt", str(a, "stichwort"));
        char buf[48];
        snprintf(buf, sizeof(buf), "{\"geloescht\":%d}", n);
        out = strdup(buf);
    } else if (!strcmp(name, "timer")) {
        int sec = integer(a, "sekunden", 0);
        if (sec <= 0) {
            s_timer_end = 0;
            out = strdup(M("{\"ok\":true,\"timer\":\"abgebrochen\"}", "{\"ok\":true,\"timer\":\"cancelled\"}"));
        } else {
            s_timer_end = time(NULL) + sec;
            s_timer_total = sec;
            s_timer_hidden = false;
            snprintf(s_timer_name, sizeof(s_timer_name), "%s", str(a, "name"));
            ui_show_timer(s_timer_name, sec, sec);
            *widget = true;
            out = strdup("{\"ok\":true}");
        }
    } else if (!strcmp(name, "einstellung")) {
        out = t_einstellung(a);
    } else if (!strcmp(name, "erinnere")) {
        out = t_erinnere(a);
    } else if (!strcmp(name, "skill")) {
        char *order = skills_search_order(str(a, "name"));
        if (order || skills_live(str(a, "name"))) memory_live();
        out = order ? t_skill_search(order, widget) : t_skill_timetable(str(a, "name"), str(a, "wert"), widget);
        if (!out) out = skills_load(str(a, "name"), str(a, "wert"));
        free(order);
    } else if (!strcmp(name, "termine")) {
        out = cal_tool_run(a, widget);
    } else if (!strcmp(name, "zuhause")) {
        ui_face(FACE_THINKING, T("Einen Moment…", "One moment…", "Un momento…", "Un instant…", "Un momento…"));
        out = home_run(str(a, "satz"));
    } else if (!strcmp(name, "eigenes_bild")) {
        out = pics_tool_run(str(a, "name"), widget);
    } else if (!strcmp(name, "abspielen")) {
        out = mp3_tool_run(a, end_session, widget);
    } else if (!strcmp(name, "liste")) {
        out = t_liste(a, widget);
    } else if (!strcmp(name, "verbrauch")) {
        const usage_t *u = usage_get();
        ui_show_usage();
        *widget = true;
        char buf[200];
        snprintf(buf, sizeof(buf), "{\"fragen_heute\":%d,\"tageslimit\":%d,\"kosten_heute_usd\":%.3f,\"kosten_monat_usd\":%.2f,\"budget_usd\":%.2f,\"akku_prozent\":%d}",
                 u->questions_today, g_cfg.tageslimit, u->cost_today, u->cost_month, g_cfg.budget_monat,
                 battery_present() ? battery_percent() : -1);
        out = strdup(buf);
    } else if (!strcmp(name, "lautstaerke")) {
        int v = integer(a, "wert", -1);
        const char *r = str(a, "richtung");
        if (v < 0) v = audio_get_volume() + (!strcmp(r, "leiser") ? -15 : 15);
        audio_set_volume(v);
        char buf[48];
        snprintf(buf, sizeof(buf), "%d", audio_get_volume());
        config_set("LAUTSTAERKE", buf);   // bleibt nach dem Neustart erhalten
        snprintf(buf, sizeof(buf), "{\"lautstaerke\":%d}", audio_get_volume());
        out = strdup(buf);
    } else if (!strcmp(name, "kurzbefehl")) {
        // Die Abschrift passte nicht (oder kam zu spaet), aber das Modell hat das Wort erkannt
        static const struct { const char *name; shortcut_t sc; } SC[] = { { "bildergalerie", SC_GALLERY }, { "abfahrten", SC_DEPARTURES },
            { "einkaufsliste", SC_SHOPPING }, { "todo", SC_TODO }, { "termine", SC_EVENTS }, { "wetter", SC_WEATHER }, { "skills", SC_SKILLS }, { "status", SC_STATUS } };
        for (size_t i = 0; i < sizeof(SC) / sizeof(SC[0]); i++)
            if (!strcmp(str(a, "anzeige"), SC[i].name)) { shortcut_set(SC[i].sc); *end_session = true; }
        out = strdup(*end_session ? "{\"ok\":true}" : M("{\"fehler\":\"unbekannte Anzeige\"}", "{\"error\":\"unknown display\"}"));
    } else if (!strcmp(name, "keine_frage")) {
        s_no_question = true;
        *end_session = true;
        out = strdup("{\"ok\":true}");
    } else if (!strcmp(name, "ruhe")) {
        int hour = integer(a, "bis_stunde", g_cfg.ruhe_bis_stunde);
        tools_quiet_set(hour);
        *end_session = true;
        out = strdup(M("{\"ok\":true,\"hinweis\":\"Verabschiede dich kurz.\"}", "{\"ok\":true,\"note\":\"Say a short goodbye.\"}"));
    } else if (!strcmp(name, "bild")) {
        ui_face(FACE_THINKING, T("Ich suche ein Foto…", "Looking for a photo…", "Busco una foto…", "Je cherche une photo…", "Cerco una foto…"));
        char title[96], err[96];
        if (image_show_wikipedia(str(a, "suchbegriff"), title, sizeof(title), err, sizeof(err))) {
            *widget = true;
            cJSON *o = cJSON_CreateObject();
            cJSON_AddBoolToObject(o, "ok", true);
            cJSON_AddStringToObject(o, "gezeigt", title);
            cJSON_AddStringToObject(o, "hinweis", M("Das Foto ist zu sehen. Sag dazu hoechstens einen kurzen Satz.", "The photo is on the display. Say at most one short sentence about it."));
            out = cJSON_PrintUnformatted(o);
            cJSON_Delete(o);
        } else {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "fehler", err);
            out = cJSON_PrintUnformatted(o);
            cJSON_Delete(o);
        }
    } else if (!strcmp(name, "abfahrten")) {
        ui_face(FACE_THINKING, TIMETABLE_TXT);
        out = t_abfahrten(a, widget);
    } else if (!strcmp(name, "verbindung")) {
        ui_face(FACE_THINKING, TIMETABLE_TXT);
        out = t_verbindung(a, widget);
    } else if (!strcmp(name, "suche")) {
        ui_face(FACE_THINKING, T("Ich schaue nach…", "Let me check…", "Voy a mirar…", "Je regarde…", "Controllo…"));
        static EXT_RAM_BSS_ATTR char answer[2400];
        char source[160];
        bool ok = search_web(str(a, "anfrage"), answer, sizeof(answer), source, sizeof(source));
        cJSON *o = cJSON_CreateObject();
        if (ok) {
            cJSON_AddStringToObject(o, "ergebnis", answer);
            if (source[0]) cJSON_AddStringToObject(o, "quelle", source);
            int lines = 1;
            for (const char *p = answer; *p; p++) lines += *p == '\n' && p[1] != '\n' && p[1];
            cJSON_AddStringToObject(o, "hinweis", lines >= 3 ?
                M("Zeig alle passenden Zeilen vollstaendig mit zeige_an, art tabelle. Sprich nur das Wichtigste, ohne Link.",
                  "Show all matching lines completely with zeige_an, art tabelle. Only say the essentials, without a link.") :
                M("Fasse das in einem Satz zusammen, ohne Link.", "Sum this up in one sentence, without a link."));
        } else {
            cJSON_AddStringToObject(o, "fehler", answer);
        }
        out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
    } else {
        out = strdup(M("{\"fehler\":\"unbekanntes Werkzeug\"}", "{\"error\":\"unknown tool\"}"));
    }
    cJSON_Delete(a);
    return out;
}
