// Prueft main/own.c (Adressen, wem welcher Key gehoert, Aufraeumen der Antwort) und ob
// main/shortcut.c "Skill <Name>" erkennt
#include <stdio.h>
#include <string.h>
#include "own.h"
#include "lang.h"
#include "shortcut.h"

lang_t lang(void) { return LANG_DE; }

static int s_bad;
#define CHECK(x) do { if (!(x)) { printf("Zeile %d: %s\n", __LINE__, #x); s_bad++; } } while (0)

static void url(const char *in, const char *want)      // want NULL = muss abgelehnt werden
{
    char out[256] = "";
    own_defaults();
    own_apply("EIGEN_URL", in);
    bool ok = own_url(OWN_CHAT, out, sizeof(out));
    if (ok != (want != NULL) || (want && strcmp(out, want))) {
        printf("Adresse %s: %s statt %s\n", in, ok ? out : "abgelehnt", want ? want : "abgelehnt");
        s_bad++;
    }
}

static void clean(const char *in, const char *want)
{
    char t[200];
    snprintf(t, sizeof(t), "%s", in);
    own_clean(t);
    if (strcmp(t, want)) { printf("Antwort \"%s\": \"%s\" statt \"%s\"\n", in, t, want); s_bad++; }
}

int main(void)
{
    #define CHAT "/v1/chat/completions"
    url("http://192.168.1.20:11434", "http://192.168.1.20:11434" CHAT);
    url("192.168.1.20:11434", "http://192.168.1.20:11434" CHAT);
    url("http://192.168.1.20:11434/v1/", "http://192.168.1.20:11434" CHAT);
    url("atze:11434", "http://atze:11434" CHAT);
    url("http://atze.fritz.box:11434/v1", "http://atze.fritz.box:11434" CHAT);
    url("http://ATZE.LOCAL/v1", "http://ATZE.LOCAL" CHAT);
    url("https://api.example.com/v1", "https://api.example.com" CHAT);
    url("api.example.com/openai", "https://api.example.com/openai/chat/completions");
    // unverschluesselt nur zu Hause
    url("http://api.example.com/v1", NULL);
    url("http://8.8.8.8/v1", NULL);
    url("http://172.15.0.1", NULL);
    url("http://172.16.0.1", "http://172.16.0.1" CHAT);
    url("http://192.168.1.20.example.com", NULL);
    url("http://10.0.0.1.2", NULL);
    url("http://10.0.0.999", NULL);
    url("http://atze.fritz.box.example.com", NULL);
    url("http://192.168.1.20@example.com", NULL);
    url("http://192.168.1.20:80@example.com", NULL);
    // Unsinn
    url("", NULL);
    url("ftp://192.168.1.20", NULL);
    url("http://192.168.1.20:0", NULL);
    url("http://192.168.1.20:99999", NULL);
    url("http://192.168.1.20/v1?x=1", NULL);
    url("http://192.168.1.20/v1 x", NULL);

    // Ein leerer Schritt nimmt Adresse und Key vom Schritt davor
    char u[256];
    own_defaults();
    own_apply("EIGEN_URL", "https://a.example.com/v1");
    own_apply("EIGEN_KEY", "ka");
    own_apply("EIGEN_TTS_KEY", "verwaist");
    CHECK(own_url(OWN_TTS, u, sizeof(u)) && !strcmp(u, "https://a.example.com/v1/audio/speech"));
    CHECK(!strcmp(own_key(OWN_TTS), "ka"));
    CHECK(!own_local(OWN_TTS));
    own_apply("EIGEN_STT_URL", "192.168.1.20:8000");
    CHECK(own_url(OWN_STT, u, sizeof(u)) && !strcmp(u, "http://192.168.1.20:8000/v1/audio/transcriptions"));
    CHECK(own_url(OWN_TTS, u, sizeof(u)) && !strcmp(u, "http://192.168.1.20:8000/v1/audio/speech"));
    CHECK(!own_key(OWN_STT)[0] && !own_key(OWN_TTS)[0]);     // der Key von a bleibt bei a
    CHECK(own_local(OWN_TTS) && !own_local(OWN_CHAT));

    // Schreiben und wieder lesen
    own_apply("EIGEN_STT_MODELL", "Systran/faster-whisper-small");
    own_apply("EIGEN_STIMME", "thorsten");
    own_apply("EIGEN_PREIS", "0.0125");
    char txt[2048], *save, again[2048];
    own_dump(txt, sizeof(txt));
    snprintf(again, sizeof(again), "%s", txt);
    own_cfg_t before = g_own;
    own_defaults();
    for (char *l = strtok_r(txt, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        char *eq = strchr(l, '=');
        CHECK(eq);
        if (!eq) continue;
        *eq = 0;
        CHECK(own_apply(l, eq + 1));
    }
    CHECK(!memcmp(before.url, g_own.url, sizeof(before.url)) && !strcmp(before.voice, g_own.voice) && before.price == g_own.price);
    char small[40];
    own_dump(small, sizeof(small));
    CHECK(strlen(small) < sizeof(small));
    CHECK(!own_apply("MODELL", "x") && !own_apply("EIGEN_QUATSCH", "x"));

    clean("51", "51");
    clean("<think>17 mal 3...</think>\n\nDas sind **51**! \xF0\x9F\x98\x80", "Das sind 51!");
    clean("17 mal 3...</think>51", "51");
    clean("<think>abgeschnitten", "");
    clean("## Liste\n- Milch\n- Brot", "Liste Milch Brot");
    clean("3 * 4 ist 12, minus 5 - 2", "3 * 4 ist 12, minus 5 - 2");
    clean("Grüße aus Köln: `ja`", "Grüße aus Köln: ja");

    CHECK(shortcut_skill("Skill, Fußball.", "Fußball"));
    CHECK(shortcut_skill("Skill Fussball", "Fußball"));
    CHECK(shortcut_skill("Still Fußball.", "Fußball") && !shortcut_skill("Sei still!", "Fußball"));
    CHECK(shortcut_skill("Starte bitte den Skill Fußball!", "Fußball"));
    CHECK(shortcut_skill("Skill Einmaleins", "Einmaleins-Quiz"));
    CHECK(shortcut_skill("Skill Einmaleins Quiz bitte", "Einmaleins-Quiz"));
    CHECK(shortcut_skill("Habilidad fútbol", "Fútbol"));
    CHECK(!shortcut_skill("Skill Fußball", "Stundenplan"));
    CHECK(!shortcut_skill("Skill", "Fußball") && !shortcut_skill("Skills.", "Fußball") && !shortcut_skill("", "Fußball"));
    CHECK(!shortcut_skill("Wer hat den Fußball erfunden?", "Fußball"));
    CHECK(!shortcut_skill("Skill Fu", "Fußball"));
    CHECK(shortcut_match("Skills") == SC_SKILLS);

    if (!s_bad) printf("Eigener Anbieter: alles in Ordnung\n");
    return s_bad != 0;
}
