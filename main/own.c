// Eigener KI-Anbieter, siehe own.h
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "own.h"

#ifdef HOST_TEST
#define EXT_RAM_BSS_ATTR
#else
#include "esp_attr.h"
#endif

EXT_RAM_BSS_ATTR own_cfg_t g_own;

static const char *const PRE[OWN_N] = { "EIGEN_", "EIGEN_STT_", "EIGEN_TTS_" };

void own_defaults(void) { memset(&g_own, 0, sizeof(g_own)); }

static void copy(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src); }

bool own_apply(const char *key, const char *val)
{
    if (strncasecmp(key, "EIGEN_", 6)) return false;
    if (!strcasecmp(key, "EIGEN_STIMME")) { copy(g_own.voice, sizeof(g_own.voice), val); return true; }
    if (!strcasecmp(key, "EIGEN_PREIS")) { g_own.price = strtof(val, NULL); if (!(g_own.price > 0)) g_own.price = 0; return true; }
    for (int s = 0; s < OWN_N; s++) {
        size_t n = strlen(PRE[s]);
        if (strncasecmp(key, PRE[s], n)) continue;
        if (!strcasecmp(key + n, "URL")) { copy(g_own.url[s], sizeof(g_own.url[s]), val); return true; }
        if (!strcasecmp(key + n, "KEY")) { copy(g_own.key[s], sizeof(g_own.key[s]), val); return true; }
        if (!strcasecmp(key + n, "MODELL")) { copy(g_own.model[s], sizeof(g_own.model[s]), val); return true; }
    }
    return false;
}

int own_dump(char *out, size_t len)
{
    size_t n = 0;
    out[0] = 0;
    for (int s = 0; s < OWN_N; s++) {
        if (n < len && g_own.url[s][0]) n += snprintf(out + n, len - n, "%sURL=%s\n", PRE[s], g_own.url[s]);
        if (n < len && g_own.key[s][0]) n += snprintf(out + n, len - n, "%sKEY=%s\n", PRE[s], g_own.key[s]);
        if (n < len && g_own.model[s][0]) n += snprintf(out + n, len - n, "%sMODELL=%s\n", PRE[s], g_own.model[s]);
    }
    if (n < len && g_own.voice[0]) n += snprintf(out + n, len - n, "EIGEN_STIMME=%s\n", g_own.voice);
    if (n < len && g_own.price > 0) n += snprintf(out + n, len - n, "EIGEN_PREIS=%.4f\n", g_own.price);
    return n < len ? n : len - 1;
}

// Welcher Eintrag gilt: ohne eigene Adresse die des vorigen Schritts, samt Key. So geht ein
// Key nie an einen anderen Server als den, fuer den er eingetragen ist.
static int source(own_step_t s)
{
    int i = s;
    while (i > 0 && !g_own.url[i][0]) i--;
    return i;
}

const char *own_key(own_step_t s) { return g_own.key[source(s)]; }

// Adresse zerlegen: "http://192.168.1.20:11434/v1". Ohne "http(s)://" gilt im Heimnetz http, sonst https.
typedef struct { bool tls; char host[80]; char port[8]; const char *path; } addr_t;

// Nur echte Heimnetz-Adressen: private IPv4-Bereiche und Namen, die es im Internet nicht gibt
static bool home_net(const char *h)
{
    int a, b, c, d, end = 0;
    if (strspn(h, "0123456789.") == strlen(h)) {
        if (sscanf(h, "%3d.%3d.%3d.%3d%n", &a, &b, &c, &d, &end) != 4 || h[end] || a > 255 || b > 255 || c > 255 || d > 255) return false;
        return a == 10 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31) || (a == 169 && b == 254);
    }
    if (!strchr(h, '.')) return true;
    static const char *const T[] = { ".local", ".lan", ".home.arpa", ".internal", ".fritz.box" };
    size_t n = strlen(h);
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        size_t t = strlen(T[i]);
        if (n > t && !strcasecmp(h + n - t, T[i])) return true;
    }
    return false;
}

static bool split(const char *u, addr_t *a)
{
    bool scheme = true;
    if (!strncasecmp(u, "http://", 7)) { a->tls = false; u += 7; }
    else if (!strncasecmp(u, "https://", 8)) { a->tls = true; u += 8; }
    else { if (strstr(u, "://")) return false; scheme = false; }
    size_t h = strspn(u, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_");
    if (!h || h >= sizeof(a->host)) return false;
    memcpy(a->host, u, h);
    a->host[h] = 0;
    u += h;
    a->port[0] = 0;
    if (*u == ':') {
        size_t p = strspn(++u, "0123456789");
        if (!p || p > 5 || atoi(u) < 1 || atoi(u) > 65535) return false;
        snprintf(a->port, sizeof(a->port), ":%.*s", (int)p, u);
        u += p;
    }
    if (*u && *u != '/') return false;      // auch "name@server"
    for (const char *c = u; *c; c++) if ((unsigned char)*c <= ' ' || strchr("?#\\\"", *c)) return false;
    a->path = u;
    if (!scheme) a->tls = !home_net(a->host);
    return a->tls || home_net(a->host);
}

bool own_url(own_step_t s, char *out, size_t len)
{
    static const char *const END[OWN_N] = { "/chat/completions", "/audio/transcriptions", "/audio/speech" };
    addr_t a;
    if (!split(g_own.url[source(s)], &a)) return false;
    int n = strlen(a.path);
    while (n && a.path[n - 1] == '/') n--;
    int w = n ? snprintf(out, len, "%s://%s%s%.*s%s", a.tls ? "https" : "http", a.host, a.port, n, a.path, END[s])
              : snprintf(out, len, "%s://%s%s/v1%s", a.tls ? "https" : "http", a.host, a.port, END[s]);
    return w > 0 && (size_t)w < len;
}

bool own_address(const char *u, const char *port, char *out, size_t len)
{
    addr_t a;
    if (!split(u, &a)) return false;
    int n = strlen(a.path);
    while (n && a.path[n - 1] == '/') n--;
    bool add = !a.port[0] && !a.tls;
    int w = snprintf(out, len, "%s://%s%s%s%.*s", a.tls ? "https" : "http", a.host, add ? ":" : a.port, add ? port : "", n, a.path);
    return w > 0 && (size_t)w < len;
}

bool own_local(own_step_t s)
{
    addr_t a;
    return split(g_own.url[source(s)], &a) && home_net(a.host);
}

void own_host(own_step_t s, char *out, size_t len)
{
    addr_t a;
    const char *u = g_own.url[source(s)];
    if (split(u, &a)) snprintf(out, len, "%s%s", a.host, a.port);
    else snprintf(out, len, "%.40s", u);
}

void own_clean(char *txt)
{
    static const char OPEN[] = "<think>", CLOSE[] = "</think>";
    char *close = strstr(txt, CLOSE), *open = strstr(txt, OPEN);
    if (close) memmove(txt, close + strlen(CLOSE), strlen(close + strlen(CLOSE)) + 1);
    else if (open) *open = 0;               // mitten im Denken abgeschnitten
    char *o = txt;
    bool line = true;                       // am Zeilenanfang
    for (const char *p = txt; *p;) {
        unsigned char c = *p;
        if (c >= 0xF0) { p++; while ((*p & 0xC0) == 0x80) p++; continue; }                     // Emojis
        if (!strncmp(p, "\xEF\xB8\x8F", 3) || !strncmp(p, "\xE2\x80\x8D", 3)) { p += 3; continue; }   // gehoeren zu Emojis
        if ((c == '*' && !(p[1] == ' ' && o > txt && o[-1] == ' ')) || c == '`' || (line && c == '#')) { p++; continue; }
        if (line && c == '-' && p[1] == ' ') { p += 2; continue; }
        if (c == '\n' || c == '\r' || c == '\t') c = ' ', line = *p != '\t';
        else if (c != ' ') line = false;
        p++;
        if (c == ' ' && (o == txt || o[-1] == ' ')) continue;
        *o++ = c;
    }
    while (o > txt && o[-1] == ' ') o--;
    *o = 0;
}
