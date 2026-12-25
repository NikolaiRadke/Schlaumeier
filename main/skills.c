#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "storage.h"
#include "lang.h"
#include "skills.h"
#include "shortcut.h"

static const char *TAG = "skills";

static const char EXAMPLE_DE[] =
    "Name: Einmaleins-Quiz\n"
    "Wann: Wenn jemand das kleine Einmaleins üben oder ein Rechenquiz spielen möchte.\n"
    "---\n"
    "Du bist jetzt Quizmaster für das kleine Einmaleins.\n"
    "- Stell immer nur eine Aufgabe, zum Beispiel \"Was ist 7 mal 8?\", und warte auf die Antwort.\n"
    "- Zeig die Aufgabe mit zeige_an auf dem Display, zum Beispiel \"7 × 8 = ?\".\n"
    "- Ist die Antwort richtig, lobe kurz und jedes Mal ein bisschen anders.\n"
    "- Ist sie falsch, nenne freundlich das richtige Ergebnis und verrate einen kleinen Merktrick.\n"
    "- Nach fünf Aufgaben sag, wie viele richtig waren, und frag, ob es weitergehen soll.\n"
    "- Fang leicht an und werde schwerer, wenn alles klappt.\n";

static const char EXAMPLE_EN[] =
    "Name: Times tables quiz\n"
    "When: When someone wants to practise the times tables or play a maths quiz.\n"
    "---\n"
    "You are now the quizmaster for the times tables (1 to 10).\n"
    "- Ask only one question at a time, for example \"What is 7 times 8?\", and wait for the answer.\n"
    "- Show the question with zeige_an on the display, for example \"7 × 8 = ?\".\n"
    "- If the answer is right, give short praise and vary it each time.\n"
    "- If it is wrong, kindly give the right result and share a little memory trick.\n"
    "- After five questions, say how many were right and ask whether to go on.\n"
    "- Start easy and get harder when everything goes well.\n";

bool skills_valid_id(const char *id)
{
    size_t n = strlen(id);
    if (!n || n > SKILL_ID_MAX) return false;
    for (const char *p = id; *p; p++)
        if (!(islower((unsigned char)*p) || isdigit((unsigned char)*p) || *p == '_' || *p == '-')) return false;
    return true;
}

bool skills_valid_path(const char *path)
{
    size_t dl = strlen(SKILL_DIR);
    if (strncmp(path, SKILL_DIR "/", dl + 1)) return false;
    const char *f = path + dl + 1;
    size_t n = strlen(f);
    if (n < 5 || strcmp(f + n - 4, ".txt")) return false;
    char id[SKILL_ID_MAX + 1];
    if (n - 4 > SKILL_ID_MAX) return false;
    memcpy(id, f, n - 4);
    id[n - 4] = 0;
    return skills_valid_id(id);
}

void skills_init(void)
{
    if (!storage_ok() || storage_exists(SKILL_DIR)) return;
    bool de = lang() == LANG_DE;
    // storage_write_bin legt den Ordner an
    const char *name = de ? SKILL_DIR "/einmaleins.txt" : SKILL_DIR "/times_tables.txt";
    const char *txt = de ? EXAMPLE_DE : EXAMPLE_EN;
    bool ok = storage_write_bin(name, txt, strlen(txt));
    ESP_LOGI(TAG, "Beispielskill %s %s", name, ok ? "angelegt" : "NICHT angelegt");
}

typedef struct {
    char id[SKILL_ID_MAX + 1];
    char name[64];
    char when[200];
    const char *body;   // zeigt in den gelesenen Text
} skill_t;

// Kopfzeilen "Name:" und "Wann:"/"When:" lesen; der Rest (nach "---" oder der
// ersten Zeile ohne bekannten Schluessel) sind die Anweisungen.
static void parse(char *txt, skill_t *s)
{
    char *p = txt;
    if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    s->body = p;
    while (*p) {
        char *nl = strchr(p, '\n');
        char *end = nl ? nl : p + strlen(p);
        char line[260];
        size_t n = end - p < (long)sizeof(line) - 1 ? (size_t)(end - p) : sizeof(line) - 1;
        memcpy(line, p, n);
        line[n] = 0;
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        char *next = nl ? nl + 1 : end;
        if (!strcmp(line, "---")) { s->body = next; return; }
        const char *v = NULL;
        char *dst = NULL;
        size_t cap = 0;
        if (!strncasecmp(line, "Name:", 5)) { v = line + 5; dst = s->name; cap = sizeof(s->name); }
        else if (!strncasecmp(line, "Wann:", 5) || !strncasecmp(line, "When:", 5)) { v = line + 5; dst = s->when; cap = sizeof(s->when); }
        else if (!strcasecmp(line, SKILL_SEARCH_MARK)) { s->body = p; return; }
        else if (line[0] == '#' || !line[0]) { p = next; s->body = next; continue; }
        if (!dst) { s->body = p; return; }   // erste Anweisungszeile
        while (*v == ' ') v++;
        strncpy(dst, v, cap - 1);
        dst[cap - 1] = 0;
        p = next;
        s->body = next;
    }
}

// Alle Skills (Kopf) einlesen. Gibt die Anzahl zurueck.
static int read_all(skill_t *out, int max)
{
    char (*files)[40] = heap_caps_calloc(SKILL_MAX, 40, MALLOC_CAP_SPIRAM);
    if (!files) return 0;
    int nf = storage_list(SKILL_DIR, files, SKILL_MAX), n = 0;
    for (int i = 0; i < nf && n < max; i++) {
        size_t l = strlen(files[i]);
        if (l < 5 || strcasecmp(files[i] + l - 4, ".txt")) continue;
        skill_t *s = &out[n];
        memset(s, 0, sizeof(*s));
        if (l - 4 > SKILL_ID_MAX) continue;
        memcpy(s->id, files[i], l - 4);
        for (char *c = s->id; *c; c++) *c = tolower((unsigned char)*c);   // FAT liefert evtl. Grossbuchstaben
        if (!skills_valid_id(s->id)) continue;
        char path[64];
        snprintf(path, sizeof(path), SKILL_DIR "/%s", files[i]);
        size_t len = 0;
        char *txt = storage_read(path, &len);
        if (!txt) continue;
        if (len > SKILL_FILE_MAX) txt[SKILL_FILE_MAX] = 0;
        parse(txt, s);
        bool has_body = false;
        for (const char *b = s->body; *b; b++) if (!isspace((unsigned char)*b)) { has_body = true; break; }
        s->body = NULL;
        free(txt);
        if (!has_body) continue;
        if (!s->name[0]) snprintf(s->name, sizeof(s->name), "%s", s->id);
        n++;
    }
    free(files);
    return n;
}

int skills_names(char names[][64], int max)
{
    skill_t *s = heap_caps_calloc(SKILL_MAX, sizeof(skill_t), MALLOC_CAP_SPIRAM);
    if (!s) return 0;
    int n = read_all(s, SKILL_MAX);
    for (int i = 0; i < n && i < max; i++) memcpy(names[i], s[i].name, 64);
    free(s);
    return n;
}

bool skills_called(const char *transcript, char id[SKILL_ID_MAX + 1])
{
    skill_t *s = heap_caps_calloc(SKILL_MAX, sizeof(skill_t), MALLOC_CAP_SPIRAM);
    if (!s) return false;
    int n = read_all(s, SKILL_MAX);
    bool hit = false;
    for (int i = 0; i < n && !hit; i++) {
        hit = shortcut_skill(transcript, s[i].name) || shortcut_skill(transcript, s[i].id);
        if (hit) strcpy(id, s[i].id);
    }
    free(s);
    return hit;
}

char *skills_summary(void)
{
    skill_t *s = heap_caps_calloc(SKILL_MAX, sizeof(skill_t), MALLOC_CAP_SPIRAM);
    if (!s) return NULL;
    int n = read_all(s, SKILL_MAX);
    char *out = NULL;
    if (n) {
        size_t cap = 2048, o = 0;
        out = malloc(cap);
        if (out) {
            o += snprintf(out + o, cap - o, "%s", M(
                "- Es gibt Skills. Passt ein Skill zur Bitte, rufe zuerst skill mit seinem Namen auf und folge dann seinen Anweisungen, "
                "bis das Thema erledigt ist. Sagt jemand \"Skill\" und einen Namen (\"Skill Einmaleins\") oder nur den Namen eines Skills, "
                "auch ungenau, dann rufe sofort skill auf, ohne Ansage oder Rückfrage, und fang gleich damit an. Sagt jemand nur \"Skills\" ohne Namen, rufe kurzbefehl mit skills auf. Skills:\n",
                "- There are skills. If a skill fits the request, first call skill with its id and then follow its instructions "
                "until the topic is done. If someone says \"skill\" and a name (\"Skill times tables\") or just the name of a skill, "
                "even roughly, call skill right away without announcing it or asking back, and start with it at once. If someone just says \"skills\" without a name, call kurzbefehl with skills. Skills:\n"));
            for (int i = 0; i < n && o < cap - 1; i++)
                o += snprintf(out + o, cap - o, "  %s (%s): %s\n", s[i].id, s[i].name,
                              s[i].when[0] ? s[i].when : M("bei Bedarf", "when useful"));
            if (o >= cap) out[cap - 1] = 0;
        }
    }
    ESP_LOGI(TAG, "%d Skills", n);
    free(s);
    return out;
}

cJSON *skills_tool(void)
{
    skill_t *s = heap_caps_calloc(SKILL_MAX, sizeof(skill_t), MALLOC_CAP_SPIRAM);
    if (!s) return NULL;
    int n = read_all(s, SKILL_MAX);
    cJSON *t = NULL;
    if (n) {
        t = cJSON_CreateObject();
        cJSON_AddStringToObject(t, "type", "function");
        cJSON_AddStringToObject(t, "name", "skill");
        cJSON_AddStringToObject(t, "description", M(
            "Lädt die Anweisungen eines Skills. Danach folgst du ihnen.",
            "Loads the instructions of a skill. Then follow them."));
        cJSON *par = cJSON_AddObjectToObject(t, "parameters");
        cJSON_AddStringToObject(par, "type", "object");
        cJSON *props = cJSON_AddObjectToObject(par, "properties");
        cJSON *name = cJSON_AddObjectToObject(props, "name");
        cJSON_AddStringToObject(name, "type", "string");
        cJSON *en = cJSON_AddArrayToObject(name, "enum");
        for (int i = 0; i < n; i++) cJSON_AddItemToArray(en, cJSON_CreateString(s[i].id));
        cJSON *req = cJSON_AddArrayToObject(par, "required");
        cJSON_AddItemToArray(req, cJSON_CreateString("name"));
    }
    free(s);
    return t;
}

char *skills_search_order(const char *id)
{
    if (!skills_valid_id(id)) return NULL;
    char path[64];
    snprintf(path, sizeof(path), SKILL_DIR "/%s.txt", id);
    char *txt = storage_read(path, NULL);
    if (!txt) return NULL;
    if (strlen(txt) > SKILL_FILE_MAX) txt[SKILL_FILE_MAX] = 0;
    skill_t s = { 0 };
    parse(txt, &s);
    const char *b = s.body;
    while (isspace((unsigned char)*b)) b++;
    size_t m = strlen(SKILL_SEARCH_MARK);
    char *out = NULL;
    if (!strncasecmp(b, SKILL_SEARCH_MARK, m) && (!b[m] || isspace((unsigned char)b[m]))) {
        b += m;
        while (isspace((unsigned char)*b)) b++;
        out = strdup(b);
    }
    free(txt);
    return out;
}

char *skills_load(const char *id)
{
    cJSON *o = cJSON_CreateObject();
    char path[64];
    char *txt = NULL;
    if (skills_valid_id(id)) {
        snprintf(path, sizeof(path), SKILL_DIR "/%s.txt", id);
        txt = storage_read(path, NULL);
    }
    if (!txt) {
        cJSON_AddBoolToObject(o, "ok", false);
        cJSON_AddStringToObject(o, M("fehler", "error"), M("Diesen Skill gibt es nicht.", "This skill does not exist."));
    } else {
        if (strlen(txt) > SKILL_FILE_MAX) txt[SKILL_FILE_MAX] = 0;
        skill_t s = { 0 };
        parse(txt, &s);
        cJSON_AddBoolToObject(o, "ok", true);
        if (s.name[0]) cJSON_AddStringToObject(o, "name", s.name);
        cJSON_AddStringToObject(o, M("anweisungen", "instructions"), s.body);
        ESP_LOGI(TAG, "Skill %s geladen", id);
    }
    free(txt);
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}
