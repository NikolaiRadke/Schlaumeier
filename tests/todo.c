// Prueft die Todo-Listen pro Person (main/todo.c)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "lang.h"
#include "storage.h"
#include "todo.h"

config_t g_cfg;
lang_t lang(void) { return LANG_DE; }

static char s_file[4000];
char *storage_read(const char *name, size_t *len) { (void)name; (void)len; return s_file[0] ? strdup(s_file) : NULL; }
bool storage_write_safe(const char *name, const char *text) { (void)name; strcpy(s_file, text); return true; }
bool storage_append_line(const char *name, const char *line) { (void)name; strcat(s_file, line); strcat(s_file, "\n"); return true; }

static int s_bad;
static void same_text(int line, const char *got, const char *want)
{
    if (strcmp(got, want)) { printf("Zeile %d:\n  %s\n  erwartet:\n  %s\n", line, got, want); s_bad++; }
}
static void run(int line, const char *action, const char *person, const char *entry, int want_who, const char *want, const char *file)
{
    int who;
    char *r = todo_run(action, person, entry, &who);
    if (!strstr(r, want) || who != want_who) { printf("Zeile %d: who %d, %s\n  erwartet: %d, %s\n", line, who, r, want_who, want); s_bad++; }
    free(r);
    same_text(line, s_file, file);
}
#define RUN(...) run(__LINE__, __VA_ARGS__)
static void lines(int line, int who, const char *want)
{
    char *t = todo_lines(who);
    same_text(line, t, want);
    free(t);
}
#define LINES(...) lines(__LINE__, __VA_ARGS__)

int main(void)
{
    // Ohne Personen wie bisher
    RUN("anzeigen", "", "", TODO_GROUPED, "{\"liste\":\"leer\"}", "");
    RUN("hinzufuegen", "", "Anna: anrufen", TODO_GROUPED, "{\"liste\":[\"Anna: anrufen\"]}", "Anna: anrufen\n");
    RUN("entfernen", "", "anrufen", TODO_GROUPED, "leer", "");
    cJSON *tool = cJSON_Parse("{\"parameters\":{\"properties\":{}}}");
    todo_extend_tool(tool);
    char *js = cJSON_PrintUnformatted(tool);
    same_text(__LINE__, js, "{\"parameters\":{\"properties\":{}}}");
    free(js);

    // Namen: Leerzeichen, doppelte, leere, mit Doppelpunkt, zu lange (Schnitt nicht mitten im Zeichen)
    people_t p;
    strcpy(g_cfg.personen, " Anna ,Özlem;; anna, a:b,Ben,ÄÄÄÄÄÄÄÄÄÄÄÄÄÄÄ,");
    people_get(&p);
    if (p.n != 4 || strcmp(p.name[1], "Özlem") || strcmp(p.name[3], "ÄÄÄÄÄÄÄÄÄÄÄ") || people_find(&p, "ÖZLEM") != 1) { printf("Namen: %d\n", p.n); s_bad++; }
    strcpy(g_cfg.personen, "1,2,3,4,5,6,7,8,9,10");
    people_get(&p);
    if (p.n != PEOPLE_MAX) { printf("Zu viele Namen: %d\n", p.n); s_bad++; }

    strcpy(g_cfg.personen, "Anna, Özlem, Ann");
    todo_extend_tool(tool);
    js = cJSON_PrintUnformatted(tool);
    if (!strstr(js, "\"enum\":[\"Anna\",\"Özlem\",\"Ann\"]")) { puts(js); s_bad++; }
    free(js);
    cJSON_Delete(tool);

    RUN("hinzufuegen", "anna", "Müll\nrausbringen", 0, "{\"person\":\"Anna\",\"liste\":[\"Müll rausbringen\"]}", "Anna: Müll rausbringen\n");
    RUN("hinzufuegen", "", "özlem: Müll rausbringen", 1, "Özlem", "Anna: Müll rausbringen\nÖzlem: Müll rausbringen\n");
    RUN("hinzufuegen", "Anna", "Anna: Mathe", 0, "[\"Müll rausbringen\",\"Mathe\"]", "Anna: Müll rausbringen\nÖzlem: Müll rausbringen\nAnna: Mathe\n");
    RUN("hinzufuegen", "", "Steuer", TODO_GROUPED, "{\"gemeinsam\":[\"Steuer\"],\"personen\":{\"Anna\":[\"Müll rausbringen\",\"Mathe\"],\"Özlem\":[\"Müll rausbringen\"],\"Ann\":\"leer\"}}",
        "Anna: Müll rausbringen\nÖzlem: Müll rausbringen\nAnna: Mathe\nSteuer\n");
    LINES(TODO_GROUPED, "Steuer\n\x01" "Anna\nMüll rausbringen\nMathe\n\x01" "Özlem\nMüll rausbringen\n");
    LINES(TODO_FLAT, "Steuer\nAnna: Müll rausbringen\nAnna: Mathe\nÖzlem: Müll rausbringen\n");
    LINES(0, "Müll rausbringen\nMathe\n");
    LINES(2, "");

    // Unbekannt, mehrdeutig, nicht da: nichts aendern
    const char *all = "Anna: Müll rausbringen\nÖzlem: Müll rausbringen\nAnna: Mathe\nSteuer\n";
    RUN("hinzufuegen", "Paul", "Bad putzen", TODO_GROUPED, "\"personen\":[\"Anna\",\"Özlem\",\"Ann\"]", all);
    RUN("entfernen", "", "MÜLL", TODO_GROUPED, "mehreren Listen", all);
    RUN("entfernen", "", "Anna", TODO_GROUPED, "nicht auf der Liste", all);
    RUN("entfernen", "Özlem", "Mathe", 1, "nicht auf der Liste", all);
    RUN("entfernen", "Özlem", "müll", 1, "leer", "Anna: Müll rausbringen\nAnna: Mathe\nSteuer\n");
    RUN("entfernen", "", "mathe", TODO_GROUPED, "Steuer", "Anna: Müll rausbringen\nSteuer\n");
    RUN("leeren", "", "", TODO_GROUPED, "\"gemeinsam\":\"leer\"", "Anna: Müll rausbringen\n");
    RUN("leeren", "Anna", "", 0, "leer", "");

    // Von Hand geschrieben: ohne Leerzeichen, ohne Zeilenende, Windows-Zeilen, leere Aufgaben
    strcpy(s_file, "ANNA:a\r\n\r\n  Ann : b\r\nAnna:\r\nAnnabell: c");
    LINES(TODO_FLAT, "Annabell: c\nAnna: a\nAnn: b\n");
    puts(s_bad ? "FEHLER" : "ok");
    return s_bad != 0;
}
