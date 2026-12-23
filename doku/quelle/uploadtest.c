// Prueft main/upload.c am Rechner mit genau den Bytes, die die Einrichtungsseite schickt.
//   gcc -I../../main uploadtest.c ../../main/upload.c -o uploadtest
//   ./uploadtest <Dateigroesse> < Bloecke > Datei      Quittungen stehen auf stderr
#include <stdio.h>
#include <stdlib.h>
#include "upload.h"

static uint32_t crc(const uint8_t *d, size_t n)
{
    uint32_t c = ~0u;
    while (n--) {
        c ^= *d++;
        for (int i = 0; i < 8; i++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static bool put(const uint8_t *d, size_t n) { return fwrite(d, 1, n, stdout) == n; }

int main(int argc, char **argv)
{
    static uint8_t block[UP_BLOCK];
    upload_t u = { .block = block, .crc = crc, .write = put };
    if (argc < 2) return 2;
    upload_begin(&u, strtoul(argv[1], NULL, 10));
    uint8_t buf[64];                   // so viel passt in ein USB-Paket
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        size_t off = 0, used;
        while (off < n) {
            up_result_t r = upload_feed(&u, buf + off, n - off, &used);
            off += used;
            if (r == UP_ACK) fprintf(stderr, "ACK %u\n", (unsigned)u.got);
            else if (r == UP_DONE) { fprintf(stderr, "DONE %u\n", (unsigned)u.got); return 0; }
            else if (r != UP_MORE) { fprintf(stderr, r == UP_CANCEL ? "CANCEL\n" : "CORRUPT\n"); return 1; }
        }
    }
    fprintf(stderr, "Ende ohne letzten Block\n");
    return 1;
}
