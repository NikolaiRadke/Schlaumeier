#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "table.h"

// Markdown-Links und Quellenangaben entfernen: "([Seite](https://...))" ganz, "[Text](https://...)" bis auf den Text
static void strip_links(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (r[0] == '(' && r[1] == '[') {
            int depth = 0;   // auch mehrere Quellen in einer Klammer
            char *p = r;
            do { depth += (*p == '(') - (*p == ')'); p++; } while (*p && depth);
            r = p;
            continue;
        }
        char *mid = *r == '[' ? strstr(r, "](") : NULL;
        char *end = mid ? strchr(mid, ')') : NULL;
        if (end) {
            for (char *p = r + 1; p < mid; p++) *w++ = *p;
            r = end + 1;
            continue;
        }
        if ((r[0] == '*' && r[1] == '*') || *r == '`') { r += *r == '`' ? 1 : 2; continue; }
        *w++ = *r++;
    }
    *w = 0;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

// Zeile ohne Rahmen "| a | b |", ">" vor einer beliebigen Spalte wandert an den Anfang
static void clean_row(char *line, char *out, int cap)
{
    bool mark = false;
    if (*line == '>') { mark = true; line = trim(line + 1); while (*line == '|' || *line == ' ') line++; }
    size_t l = strlen(line);
    if (l > 1 && line[0] == '|' && line[l - 1] == '|') { line[l - 1] = 0; line++; }
    char cells[160];
    int n = 0;
    bool start = true;
    for (char *p = line; *p && n < (int)sizeof(cells) - 1; p++) {
        if (start && *p == ' ') continue;
        if (start && *p == '>') { mark = true; continue; }
        while (*p == '|' && n && cells[n - 1] == ' ') n--;
        cells[n++] = *p;
        start = *p == '|';
    }
    while (n && cells[n - 1] == ' ') n--;
    cells[n] = 0;
    strlcpy(out, mark ? ">" : "", cap);
    strlcat(out, cells, cap);
}

static bool numbered(const char *row)
{
    size_t l = strcspn(row, "|");
    return l && row[l] && strspn(row, "0123456789. ") == l;
}

// Kommt ein Wort (ab 4 Buchstaben) der zweiten Spalte im Hinweis vor?
static bool row_matches(const char *row, const char *hint)
{
    const char *p = strchr(row, '|');
    if (!p) return false;
    p++;
    while (*p && *p != '|') {
        size_t l = strcspn(p, " |-./");
        if (l >= 4)
            for (const char *h = hint; *h; h++) if (!strncasecmp(h, p, l)) return true;
        p += l;
        if (*p && *p != '|') p++;
    }
    return false;
}

bool table_parse(const char *txt, const char *hint, table_t *t)
{
    memset(t, 0, sizeof(*t));
    int piped = 0;
    bool marked = false;
    char buf[420];
    while (*txt) {
        size_t l = strcspn(txt, "\n"), c = l < sizeof(buf) - 1 ? l : sizeof(buf) - 1;
        memcpy(buf, txt, c);
        buf[c] = 0;
        txt += l + (txt[l] != 0);
        strip_links(buf);
        char *s = trim(buf);
        if (!*s) continue;
        if (!strncasecmp(s, "Titel:", 6) || !strncasecmp(s, "Title:", 6)) {
            snprintf(t->title, sizeof(t->title), "%s", trim(s + 6));
            continue;
        }
        if (!strncasecmp(s, "Sagen:", 6) || !strncasecmp(s, "Say:", 4)) {
            snprintf(t->say, sizeof(t->say), "%s", trim(strchr(s, ':') + 1));
            continue;
        }
        bool rule = strspn(s, "-:| ") == strlen(s) || !strcmp(s, "—") || !strcmp(s, "–");
        if (rule && strchr(s, '|')) {
            // Markdown: die Zeile darueber war die Kopfzeile
            if (t->n == 1) { snprintf(t->head, sizeof(t->head), "%s", t->row[0]); t->n = 0; piped = 0; }
            continue;
        }
        if (rule) {
            if (t->n && t->n < TABLE_ROWS && strcmp(t->row[t->n - 1], "-")) strcpy(t->row[t->n++], "-");
            continue;
        }
        if (!strchr(s, '|')) {
            if (!t->n && !t->title[0]) {
                while (*s == '#' || *s == ' ') s++;
                snprintf(t->title, sizeof(t->title), "%s", s);
            }
            continue;
        }
        if (t->n >= TABLE_ROWS) continue;
        clean_row(s, t->row[t->n], sizeof(t->row[0]));
        marked |= t->row[t->n][0] == '>';
        t->n++;
        piped++;
    }
    while (t->n && !strcmp(t->row[t->n - 1], "-")) t->n--;
    if (piped < 2) return false;
    int hit = -1, hits = 0;
    for (int i = 0; i < t->n && !marked && hint; i++)
        if (numbered(t->row[i]) && row_matches(t->row[i], hint)) { hit = i; hits++; }
    if (hits == 1) {
        memmove(t->row[hit] + 1, t->row[hit], sizeof(t->row[0]) - 2);
        t->row[hit][0] = '>';
        t->row[hit][sizeof(t->row[0]) - 1] = 0;
    }
    return true;
}
