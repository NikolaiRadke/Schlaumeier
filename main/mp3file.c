// MP3-Dateien dekodieren und Namen vergleichen (siehe mp3file.h)
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "mp3file.h"

// ---- Datei --------------------------------------------------------------------------
static void fill(mp3file_t *f)
{
    if (f->pos) {
        memmove(f->buf, f->buf + f->pos, f->len - f->pos);
        f->off += f->pos;
        f->len -= f->pos;
        f->pos = 0;
    }
    while (!f->eof && f->len < MP3_BUF) {
        // Immer bis zur naechsten Blockgrenze lesen: ganze Sektoren gehen direkt in den Puffer
        int want = f->io_size - (f->off + f->len) % f->io_size;
        if (want > MP3_BUF - f->len) break;
        int r = read(f->fd, f->io, want);
        if (r < 0) { f->fail = true; f->eof = true; break; }
        if (r == 0) {
            f->eof = true;
            if (f->off + f->len < f->size) f->fail = true;   // hoert zu frueh auf: Karte weg
            break;
        }
        memcpy(f->buf + f->len, f->io, r);
        f->len += r;
    }
}

bool mp3file_open(mp3file_t *f, const char *path, uint8_t *io, int io_size)
{
    memset(f, 0, sizeof(*f));
    f->io = io;
    f->io_size = io_size;
    f->fd = open(path, O_RDONLY);
    if (f->fd < 0) return false;
    struct stat st;
    if (fstat(f->fd, &st) != 0) { close(f->fd); f->fd = -1; return false; }
    f->size = st.st_size;
    // ID3v2 ueberspringen, evtl. mehrere hintereinander. Ein Titelbild darin kann gross sein
    // und Bytes enthalten, die wie ein Frame aussehen.
    for (int i = 0; i < 4; i++) {
        if (lseek(f->fd, f->start, SEEK_SET) < 0) break;
        if (read(f->fd, io, 10) != 10 || memcmp(io, "ID3", 3)) break;
        if ((io[6] | io[7] | io[8] | io[9]) & 0x80) break;
        uint32_t n = ((uint32_t)io[6] << 21) | ((uint32_t)io[7] << 14) | ((uint32_t)io[8] << 7) | io[9];
        n += io[5] & 0x10 ? 20 : 10;
        if (n >= f->size - f->start) break;
        f->start += n;
    }
    mp3file_seek(f, f->start);
    return true;
}

void mp3file_seek(mp3file_t *f, uint32_t off)
{
    if (off < f->start || off >= f->size) off = f->start;
    f->off = f->frame_off = off;
    f->len = f->pos = 0;
    f->eof = f->fail = false;
    if (lseek(f->fd, off, SEEK_SET) < 0) f->fail = f->eof = true;
    mp3dec_init(&f->dec);
}

int mp3file_next(mp3file_t *f, int16_t *pcm)
{
    for (;;) {
        if (!f->eof && f->len - f->pos < MP3_BUF / 2) fill(f);
        if (f->fail || f->pos >= f->len) return 0;
        mp3dec_frame_info_t info;
        int n = mp3dec_decode_frame(&f->dec, f->buf + f->pos, f->len - f->pos, pcm, &info);
        if (!info.frame_bytes) {
            if (f->eof) return 0;             // nur noch Reste, z. B. ein ID3v1-Block
            f->pos = f->len;                  // voller Puffer ohne Frame: weiter hinten suchen
            continue;
        }
        f->frame_off = f->off + f->pos + info.frame_offset;
        f->pos += info.frame_bytes;
        if (n > 0) {
            f->hz = info.hz;
            f->channels = info.channels;
            f->kbps = info.bitrate_kbps;
            return n;
        }
        // Muell uebersprungen oder nach einem Sprung fehlt der Anfang (Bit-Reservoir)
    }
}

void mp3file_close(mp3file_t *f)
{
    if (f->fd >= 0) close(f->fd);
    f->fd = -1;
}

// ---- Namen --------------------------------------------------------------------------
int name_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            while (*a == '0') a++;
            while (*b == '0') b++;
            int na = 0, nb = 0;
            while (isdigit((unsigned char)a[na])) na++;
            while (isdigit((unsigned char)b[nb])) nb++;
            if (na != nb) return na - nb;
            int c = strncmp(a, b, na);
            if (c) return c;
            a += na;
            b += nb;
        } else {
            int c = tolower((unsigned char)*a) - tolower((unsigned char)*b);
            if (c) return c;
            a++;
            b++;
        }
    }
    return (unsigned char)*a - (unsigned char)*b;
}

bool name_is_mp3(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && name[0] != '.' && !strcasecmp(name + n - 4, ".mp3");
}

#define WORDS 24
#define WLEN 24
typedef struct { char w[WORDS][WLEN]; int n; } words_t;

// In Kleinbuchstaben und Woerter zerlegen, Umlaute wie "ae" (beide Schreibweisen kommen vor)
static void split(const char *s, words_t *o, bool articles)
{
    // U+00C0 bis U+00FF ohne Akzente
    static const char *const LAT[64] = {
        "a","a","a","a","ae","a","ae","c","e","e","e","e","i","i","i","i","d","n","o","o","o","o","oe","","o","u","u","u","ue","y","th","ss",
        "a","a","a","a","ae","a","ae","c","e","e","e","e","i","i","i","i","d","n","o","o","o","o","oe","","o","u","u","u","ue","y","th","y" };
    static const char *const DROP[] = { "der", "die", "das", "den", "dem", "ein", "eine", "the", "a", "el", "la", "le", "il", "mp3", NULL };
    o->n = 0;
    char w[WLEN];
    int n = 0;
    const unsigned char *end = (const unsigned char *)s + strlen(s) - (name_is_mp3(s) ? 4 : 0);   // ohne ".mp3"
    for (const unsigned char *p = (const unsigned char *)s;; p++) {
        bool last = p >= end;
        char one[2] = "";
        const char *add = one;
        bool sep = false;
        if (last) sep = true;
        else if (*p == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) add = LAT[*++p - 0x80];
        else if (*p == 0xCC && p[1] == 0x88) { p++; add = "e"; }               // zerlegtes Trema (Mac)
        else if (*p == 0xCC || *p == 0xCD) { if (p[1]) p++; add = ""; }        // andere Akzente
        else if (*p < 0x80 && isalnum(*p)) one[0] = tolower(*p);
        else sep = true;
        // auch zwischen Buchstaben und Ziffern trennen: "Folge3"
        bool split_here = sep || (n && add[0] && !isdigit((unsigned char)w[n - 1]) != !isdigit((unsigned char)add[0]));
        if (split_here && n) {
            w[n] = 0;
            char *x = w;
            while (*x == '0' && x[1]) x++;                                      // "03" = "3"
            if (o->n < WORDS) strcpy(o->w[o->n++], x);
            n = 0;
        }
        if (last) break;
        if (!sep) for (; *add && n < WLEN - 1; add++) w[n++] = *add;
    }
    if (articles) return;
    // Artikel weglassen, ausser es bleibt sonst nichts
    int k = 0;
    bool keep[WORDS];
    for (int i = 0; i < o->n; i++) {
        keep[i] = true;
        for (int d = 0; DROP[d]; d++) if (!strcmp(o->w[i], DROP[d])) keep[i] = false;
        k += keep[i];
    }
    if (!k) return;
    k = 0;
    for (int i = 0; i < o->n; i++) if (keep[i]) memmove(o->w[k++], o->w[i], WLEN);
    o->n = k;
}

// Hoechstens ein Buchstabe anders, zu viel oder zu wenig
static bool almost(const char *a, const char *b)
{
    int la = strlen(a), lb = strlen(b);
    if (abs(la - lb) > 1) return false;
    int i = 0;
    while (a[i] && a[i] == b[i]) i++;
    return !strcmp(a + i + (la >= lb), b + i + (lb >= la));
}

static int word_score(const char *q, const char *w)
{
    if (!strcmp(q, w)) return 100;
    if (isdigit((unsigned char)*q) || isdigit((unsigned char)*w)) return 0;
    size_t lq = strlen(q), lw = strlen(w), m = lq < lw ? lq : lw;
    if (m >= 4 && !strncmp(q, w, m)) return 85;    // "Drache" und "Drachen", "Sams" und "Samstage"
    if (m >= 4 && almost(q, w)) return 75;         // verhoert oder vertippt
    return 0;
}

// "Spiel das Lied ...": sagt nur, was es ist, und steht meist nicht im Namen
static bool generic(const char *w)
{
    static const char *const G[] = { "lied", "song", "musik", "stueck", "titel", "geschichte", "hoerspiel", "hoergeschichte", "hoerbuch",
        "maerchen", "datei", "music", "story", "track", "file", "cancion", "cuento", "historia", "musica", "chanson", "histoire", "musique",
        "canzone", "storia", "brano", "mit", "von", "vom", "namens", "called", "of", "de", "di", NULL };
    for (int i = 0; G[i]; i++) if (!strcmp(w, G[i])) return true;
    return false;
}

static void join(const words_t *w, int from, char *out)
{
    *out = 0;
    for (int i = from; i < w->n; i++) out = stpcpy(out, w->w[i]);
}

// Anders getrennt, sonst gleich: "La la la" und "Lalala". Vorn darf etwas davor stehen ("das Lied ...").
static bool same_letters(const char *query, const char *name, words_t *t)
{
    char *a = malloc(2 * WORDS * WLEN), *b = a + WORDS * WLEN;
    if (!a) return false;
    split(name, t, true);
    join(t, 0, b);
    split(query, t, true);
    bool hit = false;
    for (int i = 0; i < t->n && !hit; i++) {
        join(t, i, a);
        hit = strlen(b) >= 4 && !strcmp(a, b);
    }
    free(a);
    return hit;
}

int name_match(const char *query, const char *name, bool *exact)
{
    words_t *q = malloc(2 * sizeof(words_t));
    if (exact) *exact = false;
    if (!q) return 0;
    words_t *n = q + 1;
    if (same_letters(query, name, q)) {
        if (exact) *exact = true;
        free(q);
        return 100;
    }
    split(query, q, false);
    split(name, n, false);
    int sum = 0, counted = 0;
    bool number_missing = false, used[WORDS] = { false };
    for (int i = 0; i < q->n; i++) {
        int best = 0, at = -1;
        for (int k = 0; k < n->n; k++) {
            int s = used[k] ? 0 : word_score(q->w[i], n->w[k]);
            if (s > best) { best = s; at = k; }
        }
        if (at >= 0) used[at] = true;
        else if (isdigit((unsigned char)q->w[i][0])) number_missing = true;   // "Folge 3" ist nie "Folge 4"
        if (best || !generic(q->w[i])) counted++;
        sum += best;
    }
    int score = counted ? sum / counted : 0;
    if (number_missing) score /= 2;
    if (exact) {
        *exact = n->n > 0;
        for (int k = 0; k < n->n; k++) if (!used[k]) *exact = false;
    }
    free(q);
    return score;
}

bool name_valid_path(const char *path)
{
    size_t n = strlen(path);
    if (n < 5 || n > 200) return false;
    int depth = 0, part = 0;
    for (size_t i = 0; i <= n; i++) {
        unsigned char c = path[i];
        if (c == '/' || !c) {
            if (!part) return false;                                  // leer, "/" am Anfang oder "//"
            char last = path[i - 1];
            if (last == '.' || last == ' ') return false;             // mag FAT nicht, deckt auch ".." ab
            if (c && ++depth > 3) return false;
            part = 0;
            continue;
        }
        if (c < 0x20 || strchr("\\:*?\"<>|", c)) return false;
        if (!part && c == '.') return false;                          // versteckt
        if (++part > 120) return false;
    }
    const char *file = strrchr(path, '/');
    return name_is_mp3(file ? file + 1 : path);
}
