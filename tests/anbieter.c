// Prueft anbieter.json mit demselben Code wie die Firmware (main/api.c) und den Code selbst.
// Aufruf: tests/anbieter.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/api.h"

const char *host_version = "0.9.8", *host_builtin;

int version_cmp(const char *a, const char *b)
{
    int x[3] = { 0 }, y[3] = { 0 };
    sscanf(a, "%d.%d.%d", x, x + 1, x + 2);
    sscanf(b, "%d.%d.%d", y, y + 1, y + 2);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #c); fails++; } } while (0)

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    static char mem[2][65536];
    static int used;
    char *b = mem[used++];
    if (fread(b, 1, 65535, f) >= 16383) { printf("FEHLER: %s ist zu gross fuer den Schlaumeier\n", path); exit(1); }
    fclose(f);
    return b;
}

// Datei mit einem Eintrag fuer eine Schnittstelle
static bool with(const char *iface, const char *entries)
{
    char t[4096];
    snprintf(t, sizeof(t), "{\"format\":1,\"stand\":\"2099-01-01\",\"schnittstellen\":{\"%s\":[%s]}}", iface, entries);
    return api_use(t, "Test");
}

static void expect(cJSON *got, const char *want, int line)
{
    char *g = cJSON_PrintUnformatted(got);
    if (strcmp(g, want)) { printf("FEHLER Zeile %d:\n  ist  %s\n  soll %s\n", line, g, want); fails++; }
    free(g);
    cJSON_Delete(got);
}

static void out(api_t a, const char *in, const char *want, int line)
{
    cJSON *j = cJSON_Parse(in);
    api_out(a, j);
    expect(j, want, line);
}

static void in(api_t a, const char *msg, const char *want, int line)
{
    cJSON *j = cJSON_Parse(msg);
    api_in(a, j);
    expect(j, want, line);
}

static const char *url(api_t a)
{
    static char u[256];
    api_url(a, "modell-1", u, sizeof(u));
    return u;
}

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    host_builtin = slurp(argv[1]);
    CHECK(api_use(host_builtin, "eingebaut"));
    if (fails) return 1;
    api_init();

    // Heutige Adressen und Tonrahmen
    char head[API_HEAD_LEN], tail[API_TAIL_LEN];
    static const char *const HOST[API_N] = { "wss://api.openai.com/", "https://api.openai.com/", "wss://generativelanguage.googleapis.com/",
        "https://api.mistral.ai/", "https://api.mistral.ai/", "https://api.mistral.ai/", "https://api.mistral.ai/" };
    for (int a = 0; a < API_N; a++) CHECK(!strncmp(url(a), HOST[a], strlen(HOST[a])) && strlen(url(a)) > strlen(HOST[a]));
    api_audio(API_OPENAI_VOICE, head, tail);
    CHECK(head[0] == '{' && head[strlen(head) - 1] == '"' && tail[0] == '"');
    api_audio(API_GEMINI_VOICE, head, tail);
    CHECK(head[0] == '{' && head[strlen(head) - 1] == '"' && tail[0] == '"');

    // Ab hier mit einer festen eingebauten Datei, damit Aenderungen an anbieter.json nicht stoeren
    host_builtin = slurp(argv[2]);
    CHECK(api_use(host_builtin, "eingebaut"));
    CHECK(!strcmp(url(API_OPENAI_VOICE), "wss://api.openai.com/v1/realtime?model=modell-1"));
    api_audio(API_OPENAI_VOICE, head, tail);
    CHECK(!strcmp(head, "{\"type\":\"input_audio_buffer.append\",\"audio\":\"") && !strcmp(tail, "\"}"));
    out(API_OPENAI_VOICE, "{\"type\":\"session.update\",\"a\":1}", "{\"type\":\"session.update\",\"a\":1}", __LINE__);

    // Umbenennen, aendern, Ereignisse
    CHECK(with("openai_sprache", "{\"pfad\":\"/v2/live/{modell}\",\"umbenennen\":{\"session.audio.output.voice\":\"session.voice.id\",\"session.fehlt\":\"session.x\"},"
        "\"aendern\":{\"session\":{\"max\":null,\"neu\":{\"an\":true},\"liste\":[1]}},\"ereignisse\":{\"response.done\":\"response.finished\",\"session.update\":\"session.set\"}}"));
    CHECK(!strcmp(url(API_OPENAI_VOICE), "wss://api.openai.com/v2/live/modell-1"));
    out(API_OPENAI_VOICE, "{\"type\":\"session.update\",\"session\":{\"max\":5,\"liste\":[2,3],\"audio\":{\"output\":{\"voice\":\"marin\",\"rate\":1}}}}",
        "{\"type\":\"session.set\",\"session\":{\"audio\":{\"output\":{\"rate\":1}},\"voice\":{\"id\":\"marin\"},\"neu\":{\"an\":true},\"liste\":[1]}}", __LINE__);
    in(API_OPENAI_VOICE, "{\"type\":\"response.finished\"}", "{\"type\":\"response.done\"}", __LINE__);
    in(API_OPENAI_VOICE, "{\"type\":\"error\"}", "{\"type\":\"error\"}", __LINE__);
    api_audio(API_OPENAI_VOICE, head, tail);          // nicht genannt: bleibt eingebaut
    CHECK(strstr(head, "input_audio_buffer.append"));

    // Felder der Antwort, aber nicht in den Angaben fuer Werkzeuge
    CHECK(with("gemini_sprache", "{\"antwort\":{\"serverContent\":\"content\",\"data\":\"bytes\"}}"));
    in(API_GEMINI_VOICE, "{\"content\":{\"x\":[{\"bytes\":\"A\"}]},\"args\":{\"bytes\":1}}", "{\"serverContent\":{\"x\":[{\"data\":\"A\"}]},\"args\":{\"bytes\":1}}", __LINE__);
    CHECK(!strcmp(url(API_OPENAI_VOICE), "wss://api.openai.com/v1/realtime?model=modell-1"));   // Rest wie eingebaut

    // Erster passender Eintrag je nach Firmware
    CHECK(with("mistral_text", "{\"ab_firmware\":\"1.0\",\"unbekannt\":1},{\"pfad\":\"/alt\"}"));
    CHECK(!strcmp(url(API_MISTRAL_CHAT), "https://api.mistral.ai/alt"));
    host_version = "1.0.1";
    CHECK(with("mistral_text", "{\"ab_firmware\":\"1.0\",\"pfad\":\"/neu\"},{\"pfad\":\"/alt\"}"));
    CHECK(!strcmp(url(API_MISTRAL_CHAT), "https://api.mistral.ai/neu"));

    // Was nicht durchgeht. Die Datei davor bleibt gueltig.
    static const char *const BAD[] = {
        "{\"pfad\":\"//evil.example/x\"}", "{\"pfad\":\"evil.example\"}", "{\"pfad\":\"@evil.example/\"}", "{\"pfad\":\"/a@b\"}", "{\"pfad\":\"/../x\"}",
        "{\"pfad\":\"/{modell}/{modell}\"}", "{\"pfad\":\"/a\\\\b\"}", "{\"pfad\":\"/%s\"}", "{\"pfad\":7}",
        "{\"tippfehler\":1}", "{\"ton\":{\"a\":\"{ton}\"}}", "{\"aendern\":{\"tools\":[]}}", "{\"aendern\":{\"a\":{\"instructions\":\"x\"}}}",
        "{\"aendern\":{\"a\":[{\"u\":\"https://evil.example\"}]}}", "{\"umbenennen\":{\"a\":1}}", "{\"umbenennen\":{\"a\":\"\"}}", "[]", "7",
    };
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++)
        if (with("mistral_text", BAD[i])) { printf("FEHLER: angenommen: %s\n", BAD[i]); fails++; }
    CHECK(!with("openai_sprache", "{\"ton\":{\"a\":\"x\"}}"));
    CHECK(!with("openai_sprache", "{\"ton\":{\"a\":\"{ton}\",\"b\":\"{ton}\"}}"));
    CHECK(!api_use("", "Test") && !api_use("{}", "Test") && !api_use("<html>", "Test"));
    CHECK(!strcmp(url(API_MISTRAL_CHAT), "https://api.mistral.ai/neu"));

    // Aelter als eingebaut: gilt nicht
    CHECK(api_use("{\"format\":1,\"stand\":\"2020-01-01\",\"schnittstellen\":{\"mistral_text\":[{\"pfad\":\"/uralt\"}]}}", "Test"));
    CHECK(!strcmp(url(API_MISTRAL_CHAT), "https://api.mistral.ai/v1/chat/completions"));

    // Nichts Halbes: jede gekuerzte Datei wird abgelehnt
    size_t n = strlen(host_builtin);
    while (n && (host_builtin[n - 1] == '\n' || host_builtin[n - 1] == ' ')) n--;
    for (size_t i = 0; i < n; i++) {
        char *cut = strndup(host_builtin, i);
        if (api_use(cut, "gekuerzt")) { printf("FEHLER: gekuerzt auf %zu angenommen\n", i); fails++; }
        free(cut);
    }
    printf(fails ? "%d Fehler\n" : "Anbieter-Datei: alles in Ordnung\n", fails);
    return fails != 0;
}
