// Prueft main/home.c mit Antworten, wie sie Home Assistant 2026.2 gibt.
// Mit HA_URL und HA_TOKEN in der Umgebung laeuft "test <Satz>" gegen einen echten Server.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "home.h"
#include "lang.h"
#include "own.h"

lang_t lang(void) { return LANG_DE; }
const char *lang_code(void) { return "de"; }
const char *lang_name_en(void) { return "German"; }

static int s_bad, s_calls, s_status;
static const char *s_reply, *s_live, *s_speakers = "{\"n\":[\"Kenwood M-7000S\",\"Box\"],\"r\":[\"Küche\",\"Bad\"]}";
static char s_url[256], s_body[2000];
#define CHECK(x) do { if (!(x)) { printf("Zeile %d: %s\n", __LINE__, #x); s_bad++; } } while (0)

static char *curl(const char *url, const char *body, int *status)
{
    static char out[40000];
    FILE *f = fopen(s_live, "w");
    fprintf(f, "url = \"%s\"\nheader = \"Authorization: Bearer %s\"\nsilent\nwrite-out = \"\\n%%{http_code}\"\n", url, g_home.token);
    if (body) {
        fprintf(f, "header = \"Content-Type: application/json\"\ndata = \"");
        for (const char *p = body; *p; p++) { if (*p == '"' || *p == '\\') fputc('\\', f); fputc(*p, f); }
        fprintf(f, "\"\n");
    }
    fclose(f);
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "curl --noproxy '*' -K '%s'", s_live);
    f = popen(cmd, "r");
    out[fread(out, 1, sizeof(out) - 1, f)] = 0;
    pclose(f);
    char *nl = strrchr(out, '\n');
    *status = nl ? atoi(nl + 1) : 0;
    if (nl) *nl = 0;
    return *status ? strdup(out) : NULL;
}

char *home_http(const char *url, const char *body, int *status)
{
    s_calls++;
    if (s_live) return curl(url, body, status);
    if (strstr(body ? body : "", "area_name")) {
        *status = s_speakers ? 200 : 0;
        return s_speakers ? strdup(s_speakers) : NULL;
    }
    if (strstr(url, "/api/template")) { *status = 200; return strdup("[\"Steckdose\",\"Stehlampe\"]"); }
    snprintf(s_url, sizeof(s_url), "%s", url);
    snprintf(s_body, sizeof(s_body), "%s", body ? body : "");
    *status = s_status;
    return s_reply ? strdup(s_reply) : NULL;
}

static void run(int status, const char *reply, const char *want, int calls)
{
    s_status = status;
    s_reply = reply;
    s_calls = 0;
    char *r = home_run("Schalte die \"Steckdose\" ein");
    if (!strstr(r, want) || s_calls != calls) { printf("%d Aufrufe, %s\n  erwartet: %d, %s\n", s_calls, r, calls, want); s_bad++; }
    free(r);
}

static void address(const char *in, const char *want)
{
    char o[200] = "abgelehnt";
    own_address(in, "8123", o, sizeof(o));
    if (strcmp(o, want)) { printf("Adresse %s: %s statt %s\n", in, o, want); s_bad++; }
}

static void instead(const char *heard, const char *title, bool want)
{
    char *r = home_instead(heard, title);
    if (!!r != want) { printf("\"%s\" (%s): %s\n", heard, title, r ? r : "NULL"); s_bad++; }
    free(r);
}

int main(int argc, char **argv)
{
    char o[600];
    home_defaults();
    if (argc > 1) {
        s_live = argv[1];
        home_apply("HA_URL", getenv("HA_URL"));
        home_apply("HA_TOKEN", getenv("HA_TOKEN"));
        printf("Test: %d", home_test(o, sizeof(o)));
        printf(" %s\n", o);
        for (int i = 2; i < argc; i++) { char *r = home_run(argv[i]); printf("%s\n  %s\n", argv[i], r); free(r); }
        return 0;
    }
    CHECK(!home_ready() && !home_tool());
    instead("Mach das Radio leiser.", "", false);
    address("192.168.1.20", "http://192.168.1.20:8123");
    address("http://192.168.1.20:8123/", "http://192.168.1.20:8123");
    address("http://homeassistant.local:80", "http://homeassistant.local:80");
    address("https://ha.example.org", "https://ha.example.org");
    address("ha.example.org", "https://ha.example.org");
    address("http://ha.example.org:8123", "abgelehnt");
    address("192.168.1.20:8123/lovelace?x=1", "abgelehnt");

    CHECK(home_apply("HA_URL", "192.168.1.20") && home_apply("HA_TOKEN", "abc") && !home_apply("ORT", "x"));
    home_dump(o, sizeof(o));
    CHECK(!strcmp(o, "HA_URL=192.168.1.20\nHA_TOKEN=abc\n"));
    cJSON *t = home_tool();
    CHECK(t && cJSON_GetObjectItem(t, "parameters"));
    cJSON_Delete(t);

    // Radio und Lautsprecher in der Wohnung statt eigener Lautstaerke und Speicherkarte
    instead("Mach das Radio leiser.", "", true);
    instead("Schalt Radio aus.", "", true);
    instead("Mach die Musik in der Küche leiser.", "", true);
    instead("Spiel Bibi Blocksberg in der Küche", "Bibi Blocksberg", true);
    instead("Pause auf der Box", "", true);
    instead("Kenwood M-7000S aus", "", true);
    instead("Mach leiser.", "", false);
    instead("Spiel Bibi Blocksberg", "Bibi Blocksberg", false);
    instead("Spiel Monster in der Küche", "Monster in der Küche", false);
    instead("Spiel Radio Rock", "Radio Rock", false);
    instead("Wir gehen ins Badezimmer, sei leiser", "", false);
    instead("", "", false);
    s_calls = 0;
    instead("Lauter", "", false);
    CHECK(!s_calls);      // die Liste ist gemerkt

    run(200, "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Steckdose eingeschaltet\"}},\"response_type\":\"action_done\",\"data\":{\"success\":[{\"name\":\"Steckdose\"}],\"failed\":[]}}}", "\"ok\":true,\"antwort\":\"Steckdose eingeschaltet\"", 1);
    CHECK(!strcmp(s_url, "http://192.168.1.20:8123/api/conversation/process"));
    CHECK(!strcmp(s_body, "{\"text\":\"Schalte die \\\"Steckdose\\\" ein\",\"language\":\"de\"}"));
    run(200, "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Licht an\"}},\"response_type\":\"action_done\",\"data\":{\"success\":[],\"failed\":[{\"name\":\"Bad\"}]}}}", "{\"nicht_geschaltet\":[\"Bad\"]", 1);
    run(200, "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Nein\"}},\"response_type\":\"query_answer\",\"data\":{}}}", "\"antwort\":\"Nein\"", 1);
    run(200, "{\"response\":{\"speech\":{\"plain\":{\"speech\":\"Lampe existiert nicht\"}},\"response_type\":\"error\",\"data\":{\"code\":\"no_valid_targets\"}}}", "\"geraete\":[\"Steckdose\",\"Stehlampe\"]", 2);
    run(200, "{\"response\":{\"speech\":{},\"response_type\":\"error\",\"data\":{\"code\":\"failed_to_handle\"}}}", "\"fehler\":\"failed_to_handle\"}", 1);
    run(200, "kein JSON", "meldet einen Fehler", 1);
    run(500, NULL, "meldet einen Fehler", 1);
    run(401, "401: Unauthorized", "Token", 1);
    run(0, NULL, "antwortet nicht", 1);
    s_status = 401; s_reply = "401: Unauthorized";
    CHECK(!home_test(o, sizeof(o)) && !strcmp(o, "token"));
    s_status = 200; s_reply = "{\"version\":\"2026.12.2\"}";
    CHECK(home_test(o, sizeof(o)) && !strcmp(o, "2026.12.2|Steckdose, Stehlampe"));
    CHECK(home_test(o, 24) && strlen(o) < 24);
    home_apply("HA_URL", "http://example.org");
    run(200, "{}", "Adresse", 0);
    CHECK(!home_test(o, sizeof(o)) && !strcmp(o, "adresse"));
    puts(s_bad ? "Smart Home: Fehler" : "Smart Home: alles richtig");
    return s_bad != 0;
}
