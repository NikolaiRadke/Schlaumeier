// Siehe upload.h
#include <string.h>
#include "upload.h"

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

void upload_begin(upload_t *u, uint32_t total)
{
    u->head_n = 0;
    u->block_len = u->block_got = u->got = 0;
    u->total = total;
}

up_result_t upload_feed(upload_t *u, const uint8_t *d, size_t n, size_t *used)
{
    size_t i = 0;
    *used = n;
    while (i < n) {
        if (u->head_n < 8) {
            u->head[u->head_n++] = d[i++];
            if (u->head_n < 8) continue;
            u->block_len = le32(u->head);
            u->block_got = 0;
            if (u->block_len == UP_ABORT) return UP_CANCEL;
            if (!u->block_len || u->block_len > UP_BLOCK || u->block_len > u->total - u->got) return UP_CORRUPT;
            continue;
        }
        size_t m = u->block_len - u->block_got;
        if (m > n - i) m = n - i;
        memcpy(u->block + u->block_got, d + i, m);
        u->block_got += m;
        i += m;
        if (u->block_got < u->block_len) break;
        u->head_n = 0;
        *used = i;
        if (u->crc(u->block, u->block_len) != le32(u->head + 4)) return UP_CORRUPT;
        if (!u->write(u->block, u->block_len)) return UP_WRITE;
        u->got += u->block_len;
        return u->got == u->total ? UP_DONE : UP_ACK;
    }
    return UP_MORE;
}
