#include <stdio.h>
#include <string.h>
#include "config.h"
#include "lang.h"

lang_t lang(void)
{
    const char *s = g_cfg.sprache;
    if (!strncmp(s, "en", 2)) return LANG_EN;
    if (!strncmp(s, "es", 2)) return LANG_ES;
    if (!strncmp(s, "fr", 2)) return LANG_FR;
    if (!strncmp(s, "it", 2)) return LANG_IT;
    return LANG_DE;
}

const char *lang_pick(const char *de, const char *en, const char *es, const char *fr, const char *it)
{
    switch (lang()) {
        case LANG_EN: return en;
        case LANG_ES: return es;
        case LANG_FR: return fr;
        case LANG_IT: return it;
        default: return de;
    }
}

const char *lang_code(void) { return T("de", "en", "es", "fr", "it"); }
const char *lang_bcp47(void) { return T("de-DE", "en-US", "es-ES", "fr-FR", "it-IT"); }
const char *lang_name_en(void) { return T("German", "English", "Spanish", "French", "Italian"); }

static const char *const WD[LANG_COUNT][7] = {
    { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" },
    { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" },
    { "domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado" },
    { "dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi" },
    { "domenica", "lunedì", "martedì", "mercoledì", "giovedì", "venerdì", "sabato" },
};
static const char *const WDS[LANG_COUNT][7] = {
    { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" },
    { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" },
    { "dom", "lun", "mar", "mié", "jue", "vie", "sáb" },
    { "dim", "lun", "mar", "mer", "jeu", "ven", "sam" },
    { "dom", "lun", "mar", "mer", "gio", "ven", "sab" },
};
static const char *const MO[LANG_COUNT][12] = {
    { "Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember" },
    { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" },
    { "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre" },
    { "janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août", "septembre", "octobre", "novembre", "décembre" },
    { "gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre" },
};

const char *lang_weekday_in(lang_t l, int d) { return WD[l][d]; }
const char *lang_month_in(lang_t l, int m) { return MO[l][m]; }
const char *lang_weekday(int d) { return WD[lang()][(d % 7 + 7) % 7]; }
const char *lang_weekday_short(int d) { return WDS[lang()][(d % 7 + 7) % 7]; }
const char *lang_month(int m) { return MO[lang()][(m % 12 + 12) % 12]; }

void lang_date(char *out, int n, int wday, int mday, int mon)
{
    const char *w = lang_weekday(wday), *m = lang_month(mon);
    switch (lang()) {
        case LANG_EN: snprintf(out, n, "%s, %d %s", w, mday, m); break;
        case LANG_ES: snprintf(out, n, "%s, %d de %s", w, mday, m); break;
        case LANG_FR: snprintf(out, n, "%s %d %s", w, mday, m); break;
        case LANG_IT: snprintf(out, n, "%s %d %s", w, mday, m); break;
        default: snprintf(out, n, "%s, %d. %s", w, mday, m); break;
    }
    // Wochentag am Satzanfang gross (lunes -> Lunes); UTF-8-Umlaute kommen dort nicht vor
    if (out[0] >= 'a' && out[0] <= 'z') out[0] -= 32;
}

// Voxtral-Standardstimmen (docs.mistral.ai, Stand 12/2026)
typedef struct { const char *id; lang_t lang; } mvoice_t;
static const mvoice_t MV[] = {
    { "voice_481", LANG_DE },   // Heidi
    { "voice_478", LANG_EN }, { "voice_447", LANG_EN }, { "voice_485", LANG_EN }, { "voice_3150", LANG_EN },
    { "voice_1787", LANG_EN }, { "voice_1786", LANG_EN }, { "voice_1788", LANG_EN }, { "voice_590", LANG_EN },
    { "voice_591", LANG_EN }, { "voice_3149", LANG_EN }, { "voice_3147", LANG_EN },
    { "voice_483", LANG_ES },   // Elena
    { "voice_592", LANG_FR }, { "voice_3137", LANG_FR }, { "voice_589", LANG_FR }, { "voice_3141", LANG_FR },
    { "voice_482", LANG_IT },   // Lorenzo
};

const char *lang_mistral_voice(void)
{
    static const char *const DEF[LANG_COUNT] = { "voice_481", "voice_478", "voice_483", "voice_592", "voice_482" };
    const char *v = g_cfg.mistral_stimme;
    if (!v[0]) return DEF[lang()];
    for (size_t i = 0; i < sizeof(MV) / sizeof(MV[0]); i++)
        if (!strcmp(v, MV[i].id)) return MV[i].lang == lang() ? v : DEF[lang()];
    return v;   // eigene oder unbekannte Stimme: so lassen
}
