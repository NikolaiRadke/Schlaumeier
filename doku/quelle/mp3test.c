// Prueft main/mp3file.c am Rechner:
//   gcc -O2 -I../../main mp3test.c ../../main/mp3file.c -lm -o out/mp3test
//   out/mp3test                      Namen vergleichen und sortieren
//   out/mp3test datei.mp3 aus.raw    dekodieren (16 Bit), dazu Springen pruefen
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mp3file.h"

static int bad;
#define CHECK(x) do { if (!(x)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #x); bad++; } } while (0)

static int m(const char *q, const char *n) { bool e; return name_match(q, n, &e); }

static void names(void)
{
    bool e;
    CHECK(m("das Sams", "Das Sams") == 100);
    CHECK(m("Sams", "Eine Woche voller Samstage") >= 60);
    CHECK(m("Bären", "Baerengeschichten") >= 60);
    CHECK(m("Bären", "Bären") == 100);              // Umlaut in zwei Zeichen (Mac)
    CHECK(m("drei Fragezeichen Folge 3", "Drei Fragezeichen/Folge 03") == 100);
    CHECK(m("drei Fragezeichen Folge 3", "Drei Fragezeichen/Folge 13") < 60);
    CHECK(m("Folge 3", "Folge3.mp3") == 100);
    CHECK(m("Ronja Räubertochter", "Ronja Raeubertochter") == 100);
    CHECK(m("Pipi Langstrumpf", "Pippi Langstrumpf") >= 60);
    CHECK(m("Bibi Blocksberg", "Benjamin Blümchen") < 60);
    CHECK(m("Emil", "Das Sams") == 0);
    CHECK(m("", "Das Sams") == 0);
    CHECK(m("!!!", "???") == 0);
    CHECK(name_match("Sams", "Das Sams", &e) == 100 && e);
    CHECK(name_match("Sams", "Das Sams 2", &e) == 100 && !e);
    CHECK(name_match("Lalala", "Lalala.mp3", &e) == 100 && e);
    CHECK(name_match("La la la", "Lalala.mp3", &e) == 100 && e);        // so kommt es aus der Spracherkennung
    CHECK(m("das Lied Lalala", "Lalala") == 100 && m("das Lied la la la", "Lalala.mp3") == 100);
    CHECK(m("die Geschichte vom Räuber Hotzenplotz", "Räuber Hotzenplotz") == 100);
    CHECK(m("das Lied Lalala", "Lied vom Mond") < 60 && m("ein Lied", "Lalala") == 0);
    CHECK(name_cmp("Folge 2", "Folge 10") < 0);
    CHECK(name_cmp("02 b", "2 a") > 0);
    CHECK(name_cmp("Anna", "berta") < 0);
    CHECK(name_cmp("x", "x") == 0);
    CHECK(name_is_mp3("a.MP3") && !name_is_mp3("._a.mp3") && !name_is_mp3(".mp3") && !name_is_mp3("a.wav"));
    CHECK(name_valid_path("Das Sams/01 Anfang.mp3") && name_valid_path("Lied.mp3") && name_valid_path("A/B/C/d.mp3"));
    CHECK(!name_valid_path("../x.mp3") && !name_valid_path("a/../x.mp3") && !name_valid_path("/x.mp3") && !name_valid_path("a//x.mp3"));
    CHECK(!name_valid_path("a/b.txt") && !name_valid_path("a\\b.mp3") && !name_valid_path("A/B/C/D/e.mp3") && !name_valid_path(".x/a.mp3"));
    CHECK(!name_valid_path("a./x.mp3") && !name_valid_path("a /x.mp3") && !name_valid_path("a:b.mp3"));
    printf("Namen: %s\n", bad ? "FEHLER" : "ok");
}

int main(int argc, char **argv)
{
    if (argc < 3) { names(); return bad != 0; }
    static mp3file_t f;
    static int16_t pcm[MP3_PCM];
    static uint8_t io[4096];
    if (!mp3file_open(&f, argv[1], io, sizeof(io))) { printf("%s fehlt\n", argv[1]); return 1; }
    FILE *o = fopen(argv[2], "wb");
    long total = 0, frames = 0;
    uint32_t mid = 0, prev = 0;
    int n;
    while ((n = mp3file_next(&f, pcm)) > 0) {
        fwrite(pcm, 2 * f.channels, n, o);
        CHECK(frames == 0 || f.frame_off > prev);
        prev = f.frame_off;
        if (!mid && f.frame_off > f.size / 2) mid = f.frame_off;
        total += n;
        frames++;
    }
    fclose(o);
    CHECK(!f.fail);
    printf("%s: %d Hz, %d Kanal, %ld Frames, %.2f s, ID3 %u Bytes\n", argv[1], f.hz, f.channels, frames, (double)total / f.hz, (unsigned)f.start);
    mp3file_seek(&f, mid);                           // Fortsetzen ab der Mitte
    long rest = 0;
    while ((n = mp3file_next(&f, pcm)) > 0) { if (!rest) CHECK(f.frame_off - mid < 6000); rest += n; }
    printf("  ab der Mitte noch %.2f s\n", (double)rest / f.hz);
    CHECK(rest > 0 && !f.fail);
    mp3file_close(&f);
    return bad != 0;
}
