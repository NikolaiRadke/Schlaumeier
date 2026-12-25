#pragma once
// Sprache des Schlaumeiers (SPRACHE=de|en|es|fr|it, Standard de).
// T(de, en, es, fr, it) waehlt einen Text fuer Bildschirm und Ansagen.
// M(de, en) waehlt Texte, die nur das Sprachmodell liest (Anweisungen,
// Werkzeuge): Deutsch fuer de, sonst Englisch plus "Sprich immer <Sprache>".
// Alle Varianten eines Formats muessen dieselben %-Platzhalter in derselben
// Reihenfolge haben.

typedef enum { LANG_DE, LANG_EN, LANG_ES, LANG_FR, LANG_IT, LANG_COUNT } lang_t;

lang_t lang(void);
const char *lang_code(void);      // "de", "en", ...
const char *lang_bcp47(void);     // "de-DE", "en-US", ...
const char *lang_name_en(void);   // "German", "English", ... (fuer Anweisungen)
const char *lang_pick(const char *de, const char *en, const char *es, const char *fr, const char *it);

#define T(de, en, es, fr, it) lang_pick(de, en, es, fr, it)
#define M(de, en) (lang() == LANG_DE ? (de) : (en))

// Wochentag (0 = Sonntag) und Monat (0 = Januar) in der eingestellten Sprache
const char *lang_weekday(int wday);
const char *lang_weekday_short(int wday);
const char *lang_month(int mon);
const char *lang_weekday_in(lang_t l, int wday);     // in einer bestimmten Sprache
const char *lang_month_in(lang_t l, int mon);
// "Montag, 21. Dezember" / "Monday, 21 December" / "lunes, 21 de diciembre" ...
void lang_date(char *out, int n, int wday, int mday, int mon);

// Mistral-Stimme: eingestellte Stimme, wenn sie zur Sprache passt, sonst die
// Standardstimme der Sprache (Heidi, Sheila, Elena, Marie, Lorenzo)
const char *lang_mistral_voice(void);

#define LISTEN_TXT T("Ich höre…", "Listening…", "Te escucho…", "J’écoute…", "Ti ascolto…")
