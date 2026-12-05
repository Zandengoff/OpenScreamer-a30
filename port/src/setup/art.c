/*
 * art.c - PCX, BKK and SPR decoders for the extractor's menu.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "art.h"

static uint32_t le32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void palette_rgb(const unsigned char *q, uint32_t pal[256])
{
    for (int i = 0; i < 256; i++)
        pal[i] = 0xff000000u | (uint32_t)q[3 * i] << 16 |
                 (uint32_t)q[3 * i + 1] << 8 | q[3 * i + 2];
}

void pic_free(pic8 *p)
{
    if (!p) return;
    free(p->idx);
    p->idx = NULL;
    p->w = p->h = 0;
}

int pic_pcx(const unsigned char *d, size_t n, pic8 *out)
{
    if (!d || n < 128 + 769 || d[0] != 0x0a || d[2] != 1 || d[3] != 8) return 0;
    if (d[65] != 1) return 0;                       /* one plane */
    int xmin = d[4] | d[5] << 8, ymin = d[6] | d[7] << 8;
    int xmax = d[8] | d[9] << 8, ymax = d[10] | d[11] << 8;
    int bpl = d[66] | d[67] << 8;
    int w = xmax - xmin + 1, h = ymax - ymin + 1;
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048 || bpl < w) return 0;
    unsigned char *idx = malloc((size_t)w * (size_t)h);
    if (!idx) return 0;
    memset(idx, 0, (size_t)w * (size_t)h);
    size_t p = 128;
    for (int y = 0; y < h; y++) {
        int x = 0;
        while (x < bpl && p < n - 769) {
            int c = d[p++], run = 1;
            if ((c & 0xc0) == 0xc0) { run = c & 0x3f; c = d[p++]; }
            while (run-- > 0 && x < bpl) {
                if (x < w) idx[(size_t)y * (size_t)w + x] = (unsigned char)c;
                x++;
            }
        }
    }
    if (d[n - 769] != 0x0c) { free(idx); return 0; }
    palette_rgb(d + n - 768, out->pal);
    out->w = w;
    out->h = h;
    out->idx = idx;
    return 1;
}

int pic_bkk(const unsigned char *d, size_t n, pic8 *out)
{
    if (!d || n < 24 + 768) return 0;
    int w = (int)le32(d + 8), h = (int)le32(d + 12);
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;
    size_t pixels = (size_t)w * (size_t)h;
    if (n != 24 + pixels + 768) return 0;           /* the format has no padding */
    unsigned char *idx = malloc(pixels);
    if (!idx) return 0;
    memcpy(idx, d + 24, pixels);
    palette_rgb(d + 24 + pixels, out->pal);
    out->w = w;
    out->h = h;
    out->idx = idx;
    return 1;
}

int spr_get(const unsigned char *d, size_t n, int index, const unsigned char **px,
            int *w, int *h)
{
    if (!d || n < 8) return 0;
    int32_t count, pixels;
    memcpy(&count, d, 4);
    memcpy(&pixels, d + 4, 4);
    if (count <= 0 || count > 4096 || pixels <= 0 || index < 0 || index >= count) return 0;
    if (8 + (size_t)count * 20 > n) return 0;
    int32_t rec[5];
    memcpy(rec, d + 8 + (size_t)index * 20, sizeof rec);
    int32_t sw = rec[2], sh = rec[3], at = rec[4];
    if (sw <= 0 || sh <= 0 || at < 0) return 0;
    size_t base = 8 + (size_t)count * 20;
    size_t need = (size_t)sw * (size_t)sh;
    if (base + (size_t)at + need > n) return 0;
    *px = d + base + (size_t)at;
    *w = sw;
    *h = sh;
    return 1;
}
