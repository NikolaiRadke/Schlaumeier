// Todo-Listen pro Person, siehe todo.h
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "storage.h"
#include "todo.h"
#include "ui.h"

// Naechstes Byte in Kleinbuchstaben, auch Ä, Ö, É ... (UTF-8: C3 80 bis C3 9E)
static unsigned char low(const char *s, int i)
{
    unsigned char c = s[i];
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (i > 0 && (unsigned char)s[i - 1] == 0xC3 && c >= 0x80 && c <= 0x9E && c != 0x97) return c + 32;
    return c;
}

static bool same(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!a[i] || !b[i] || low(a, i) != low(b, i)) return false;
    return true;
}

static bool contains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; n && *hay; hay++) if (same(hay, needle, n)) return true;
    return false;
}

void people_get(people_t *p)
{
    p->n = 0;
    for (const char *s = g_cfg.personen; *s && p->n < PEOPLE_MAX; ) {
        size_t l = strcspn(s, ",;");
        const char *next = s + l + (s[l] != 0);
        while (l && *s == ' ') { s++; l--; }
        while (l && s[l - 1] == ' ') l--;
        if (l >= PERSON_LEN) {
            l = PERSON_LEN - 1;
            while (l && ((unsigned char)s[l] & 0xC0) == 0x80) l--;   // UTF-8-Grenze
        }
        char *name = p->name[p->n];
        memcpy(name, s, l);
        name[l] = 0;
        if (l && !strchr(name, ':') && people_find(p, name) < 0) p->n++;
        s = next;
    }
}

int people_find(const people_t *p, const char *name)
{
    for (int i = 0; i < p->n; i++)
        if (strlen(name) == strlen(p->name[i]) && same(name, p->name[i], strlen(name))) return i;
    return -1;
}

// Wem gehoert die Zeile (-1 = allen)? *text zeigt auf die Aufgabe ohne den Namen.
static int owner(const people_t *p, const char *line, const char **text)
{
    while (*line == ' ') line++;
    *text = line;
    for (int i = 0; i < p->n; i++) {
        size_t l = strlen(p->name[i]);
        if (!same(line, p->name[i], l)) continue;
        const char *t = line + l;
        while (*t == ' ') t++;
        if (*t != ':') continue;
        do t++; while (*t == ' ');
        *text = t;
        return i;
    }
    return -1;
}

// Naechste nicht leere Zeile, zerlegt den Text
static char *next_line(char **save)
{
    char *l;
    while ((l = strtok_r(NULL, "\r\n", save)))
        if (l[strspn(l, " ")]) return l;
    return NULL;
}
#define EACH_LINE(l, txt) \
    char *l##_save = (txt), *l = l##_save ? next_line(&l##_save) : NULL; l; l = next_line(&l##_save)

char *todo_lines(int who)
{
    people_t p;
    people_get(&p);
    char *txt = storage_read(LIST_TODO_FILE, NULL);
    size_t cap = (txt ? strlen(txt) : 0) + 2;
    for (int i = 0; i < p.n; i++) cap += strlen(p.name[i]) + 2;
    // Jede Zeile wird hoechstens um das Leerzeichen nach "Name:" laenger
    for (const char *c = txt; c && *c; c++) cap += *c == '\n';
    char *out = malloc(cap + 1);
    if (!out) { free(txt); return NULL; }
    size_t n = 0;
    out[0] = 0;
    for (int g = who >= 0 ? who : -1; g < (who >= 0 ? who + 1 : p.n); g++) {
        char *copy = txt ? strdup(txt) : NULL;
        bool head = who == TODO_GROUPED && g >= 0;
        for (EACH_LINE(l, copy)) {
            const char *t;
            if (owner(&p, l, &t) != g || !*t) continue;
            if (head) n += snprintf(out + n, cap - n, "%c%s\n", TODO_HEAD, p.name[g]);
            head = false;
            if (who == TODO_FLAT && g >= 0) n += snprintf(out + n, cap - n, "%s: %s\n", p.name[g], t);
            else n += snprintf(out + n, cap - n, "%s\n", t);
        }
        free(copy);
    }
    free(txt);
    return out;
}

static cJSON *entries(int who)
{
    cJSON *arr = cJSON_CreateArray();
    char *txt = todo_lines(who);
    for (EACH_LINE(l, txt)) cJSON_AddItemToArray(arr, cJSON_CreateString(l));
    free(txt);
    return arr;
}

static void add_entries(cJSON *o, const char *key, cJSON *arr)
{
    if (cJSON_GetArraySize(arr)) { cJSON_AddItemToObject(o, key, arr); return; }
    cJSON_Delete(arr);
    cJSON_AddStringToObject(o, key, M("leer", "empty"));
}

static char *fail(const char *msg, const people_t *p)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, M("fehler", "error"), msg);
    if (p) {
        cJSON *arr = cJSON_AddArrayToObject(o, M("personen", "people"));
        for (int i = 0; i < p->n; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(p->name[i]));
    }
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

// Entfernt die Aufgaben von who, in denen needle vorkommt (NULL = alle).
static bool drop(const people_t *p, int who, const char *needle)
{
    char *txt = storage_read(LIST_TODO_FILE, NULL);
    char *out = txt ? malloc(strlen(txt) + 2) : NULL;
    if (!out) { free(txt); return !txt; }
    size_t n = 0;
    for (EACH_LINE(l, txt)) {
        const char *t;
        int o = owner(p, l, &t);
        if (o == who && (!needle || contains(t, needle))) continue;
        size_t len = strlen(l);
        memcpy(out + n, l, len);
        n += len;
        out[n++] = '\n';
    }
    out[n] = 0;
    bool ok = storage_write_safe(LIST_TODO_FILE, out);
    free(out);
    free(txt);
    return ok;
}

char *todo_run(const char *action, const char *person, const char *entry, int *who)
{
    people_t p;
    people_get(&p);
    *who = TODO_GROUPED;
    int i = -1;
    if (person[0] && (i = people_find(&p, person)) < 0)
        return fail(M("Diese Person hat keine eigene Liste. Personen traegt man auf der Einrichtungsseite unter Notizen ein.",
                      "This person has no list of their own. People are entered on the setup page under notes."), &p);
    const char *t;
    int named = owner(&p, entry, &t);       // "Anna: Zimmer aufräumen" ohne person
    if (named >= 0 && (i < 0 || named == i)) { i = named; entry = t; }
    if (i >= 0) *who = i;

    bool ok = true;
    if (!strcmp(action, "hinzufuegen") && entry[0]) {
        size_t cap = strlen(entry) + PERSON_LEN + 3;
        char *line = malloc(cap);
        if (line) {
            snprintf(line, cap, "%s%s%s", i >= 0 ? p.name[i] : "", i >= 0 ? ": " : "", entry);
            for (char *c = line; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
        }
        ok = line && storage_append_line(LIST_TODO_FILE, line);
        free(line);
    } else if (!strcmp(action, "entfernen") && entry[0]) {
        // Ohne Person: nur, wenn klar ist, wessen Aufgabe gemeint ist
        int hits = 0, of = -1;
        bool mixed = false;
        char *txt = storage_read(LIST_TODO_FILE, NULL);
        for (EACH_LINE(l, txt)) {
            int o = owner(&p, l, &t);
            if ((i >= 0 && o != i) || !contains(t, entry)) continue;
            mixed |= hits++ && o != of;
            of = o;
        }
        free(txt);
        if (mixed) return fail(M("Das steht auf mehreren Listen, nichts entfernt. Frag, wer gemeint ist.",
                                 "This is on more than one list, nothing removed. Ask whose task is meant."), &p);
        if (!hits) return fail(M("Das steht nicht auf der Liste.", "This is not on the list."), NULL);
        ok = drop(&p, of, entry);
    } else if (!strcmp(action, "leeren")) {
        ok = drop(&p, i, NULL);
    }
    if (!ok) return fail(M("Speichern fehlgeschlagen", "saving failed"), NULL);

    cJSON *o = cJSON_CreateObject();
    if (i >= 0) {
        cJSON_AddStringToObject(o, "person", p.name[i]);
        add_entries(o, "liste", entries(i));
    } else if (!p.n) {
        add_entries(o, "liste", entries(TODO_FLAT));
    } else {
        // Gemeinsame Aufgaben und die der Personen getrennt
        cJSON *arr = cJSON_CreateArray(), *all = cJSON_CreateObject();
        char *txt = storage_read(LIST_TODO_FILE, NULL);
        for (EACH_LINE(l, txt)) if (owner(&p, l, &t) < 0) cJSON_AddItemToArray(arr, cJSON_CreateString(t));
        free(txt);
        add_entries(o, M("gemeinsam", "shared"), arr);
        for (int k = 0; k < p.n; k++) add_entries(all, p.name[k], entries(k));
        cJSON_AddItemToObject(o, M("personen", "people"), all);
    }
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return out;
}

void todo_extend_tool(cJSON *tool)
{
    people_t p;
    people_get(&p);
    cJSON *props = cJSON_GetObjectItem(cJSON_GetObjectItem(tool, "parameters"), "properties");
    if (!p.n || !props) return;
    cJSON *o = cJSON_AddObjectToObject(props, "person");
    cJSON_AddStringToObject(o, "type", "string");
    cJSON *names = cJSON_AddArrayToObject(o, "enum");
    for (int i = 0; i < p.n; i++) cJSON_AddItemToArray(names, cJSON_CreateString(p.name[i]));
    cJSON_AddStringToObject(o, "description",
        M("Nur bei todo: wessen Aufgaben. Weglassen fuer die gemeinsame Liste, beim Anzeigen fuer alle. "
          "Sagt jemand 'ich', ohne dass der Name klar ist, frag kurz, wer spricht.",
          "Only for todo: whose tasks. Omit for the shared list, or to show everyone's. "
          "If someone says 'I' and it isn't clear who that is, briefly ask who is speaking."));
}
