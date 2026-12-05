/*
 * container.c - reading the game's .DAT containers (for the setup menu art).
 *
 * The LZW is the port's own decoder (port.c, itself the game's 0x4d120):
 * codes of 9 to 12 bits, lowest bit first, clear 256, end 257, first
 * assignable 258, a wider code when next_free reaches 512 / 1024 / 2048.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "container.h"

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static long lzw_decode(const unsigned char *src, long n, unsigned char *out, long want)
{
    static const unsigned mask[13] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1ff, 0x3ff, 0x7ff, 0xfff };
    short prefix[4096];
    unsigned char suffix[4096], stack[4100];
    long bit = 0, got = 0;
    int width = 9, threshold = 0x200, next = 0x102, prev = -1;
    while (got < want) {
        long at = bit >> 3;
        if (bit + width > n * 8) break;
        unsigned v = src[at] | (at + 1 < n ? (unsigned)src[at + 1] << 8 : 0) |
                     (at + 2 < n ? (unsigned)src[at + 2] << 16 : 0);
        int code = (int)((v >> (bit & 7)) & mask[width]);
        bit += width;
        if (code == 0x101) break;
        if (code == 0x100) { width = 9; threshold = 0x200; next = 0x102; prev = -1; continue; }
        int sp = 0, c = code, first;
        if (code >= next) {
            if (prev < 0 || code > next) return -1;
            c = prev;
        }
        while (c > 0xff) { if (sp >= 4096) return -1; stack[sp++] = suffix[c]; c = prefix[c]; }
        first = c;
        stack[sp++] = (unsigned char)c;
        while (sp > 0 && got < want) out[got++] = stack[--sp];
        if (code >= next && got < want) out[got++] = (unsigned char)first;
        if (prev >= 0 && next < 4096) {
            prefix[next] = (short)prev;
            suffix[next] = (unsigned char)first;
            next++;
            if (next >= threshold && width != 12) { width++; threshold *= 2; }
        }
        prev = code;
    }
    return got;
}

unsigned char *dat_get(const unsigned char *dat, size_t len, const char *name,
                       size_t *out_len)
{
    if (!dat || len < 8) return NULL;
    uint32_t dsize = le32(dat + len - 4);
    if (dsize > len - 4) return NULL;
    long dir = (long)(len - 4 - dsize);
    long nent = (long)(dsize / 32);
    for (long i = 0; i < nent; i++) {
        const unsigned char *r = dat + dir + 32 * i;
        char nm[17];
        int k = 0;
        while (k < 16 && r[k] != 0x3a) { nm[k] = (char)(r[k] ^ 0x3a); k++; }
        nm[k] = 0;
        if (!k || strcasecmp(nm, name)) continue;
        long off = (long)le32(r + 16), stored = (long)le32(r + 20), real = (long)le32(r + 24);
        uint32_t method = le32(r + 28);
        if (off < 0 || stored < 0 || off + stored > dir || real <= 0 || real > (32L << 20)) return NULL;
        unsigned char *buf = malloc((size_t)real + 1);
        if (!buf) return NULL;
        long got;
        if (method) {
            got = lzw_decode(dat + off, stored, buf, real);
        } else {
            got = stored < real ? stored : real;
            memcpy(buf, dat + off, (size_t)got);
        }
        if (got != real) { free(buf); return NULL; }
        buf[real] = 0;
        if (out_len) *out_len = (size_t)real;
        return buf;
    }
    return NULL;
}
