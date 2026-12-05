/*
 * a30_icon.c - the spruceOS menu picture, made on the device from the game.
 *
 * The A30's Games -> Ports list shows a picture from ../Imgs/<entry>.png (or
 * .qoi).  OpenScreamer has no artwork of its own to ship: the picture is the
 * game's own SCREAMER logo, sprite 15 of GRAF/MENUL.SPR (the wordmark the
 * menu slides in), taken out of the sprite sheet exactly as it is, with its
 * transparent background.  Every pixel came out of the installed game's
 * containers at run time; nothing here is compiled in.
 *
 * The PNG writer (stored deflate blocks, adler32, crc32) and the QOI encoder
 * follow the JGR Portable A30 setup's menu-icon writer (MIT).
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "port.h"
#include "a30.h"

#define ICON_DIR  "../Imgs"
#define ICON_NAME "OpenScreamer"

static uint32_t crc_table[256];
static int crc_ready;

static uint32_t crc32_of(uint32_t crc, const unsigned char *data, size_t bytes)
{
    if (!crc_ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_table[i] = c;
        }
        crc_ready = 1;
    }
    while (bytes--) crc = crc_table[(crc ^ *data++) & 255u] ^ (crc >> 8);
    return crc;
}

static void be32(unsigned char *out, uint32_t v)
{
    out[0] = (unsigned char)(v >> 24);
    out[1] = (unsigned char)(v >> 16);
    out[2] = (unsigned char)(v >> 8);
    out[3] = (unsigned char)v;
}

static int png_chunk(FILE *f, const char *type, const unsigned char *data, size_t n)
{
    unsigned char head[8], sum[4];
    be32(head, (uint32_t)n);
    memcpy(head + 4, type, 4);
    if (fwrite(head, 1, sizeof head, f) != sizeof head) return -1;
    if (n && fwrite(data, 1, n, f) != n) return -1;
    uint32_t c = crc32_of(0xffffffffu, (const unsigned char *)type, 4);
    if (n) c = crc32_of(c, data, n);
    be32(sum, c ^ 0xffffffffu);
    return fwrite(sum, 1, sizeof sum, f) == sizeof sum ? 0 : -1;
}

static uint32_t adler32_of(const unsigned char *data, size_t n)
{
    uint32_t a = 1, b = 0;
    while (n--) {
        a += *data++;
        if (a >= 65521u) a -= 65521u;
        b += a;
        if (b >= 65521u) b %= 65521u;
    }
    return (b << 16) | a;
}

static int write_png(const char *path, int w, int h, const uint32_t *px)
{
    const size_t row = 1u + (size_t)w * 4u;
    const size_t raw_n = row * (size_t)h;
    unsigned char *raw = malloc(raw_n);
    if (!raw) return -1;
    for (int y = 0; y < h; y++) {
        unsigned char *p = raw + (size_t)y * row;
        *p++ = 0;
        for (int x = 0; x < w; x++) {
            const uint32_t c = px[(size_t)y * (size_t)w + (size_t)x];
            *p++ = (unsigned char)c;
            *p++ = (unsigned char)(c >> 8);
            *p++ = (unsigned char)(c >> 16);
            *p++ = (unsigned char)(c >> 24);
        }
    }
    size_t blocks = (raw_n + 65534u) / 65535u;
    if (!blocks) blocks = 1;
    unsigned char *z = malloc(2u + raw_n + blocks * 5u + 4u);
    if (!z) { free(raw); return -1; }
    size_t zl = 0, off = 0;
    z[zl++] = 0x78; z[zl++] = 0x01;
    do {
        size_t n = raw_n - off;
        if (n > 65535u) n = 65535u;
        const int last = off + n == raw_n;
        z[zl++] = (unsigned char)(last ? 1 : 0);
        z[zl++] = (unsigned char)n;
        z[zl++] = (unsigned char)(n >> 8);
        z[zl++] = (unsigned char)~n;
        z[zl++] = (unsigned char)(~n >> 8);
        memcpy(z + zl, raw + off, n);
        zl += n;
        off += n;
    } while (off < raw_n);
    uint32_t ad = adler32_of(raw, raw_n);
    z[zl++] = (unsigned char)(ad >> 24);
    z[zl++] = (unsigned char)(ad >> 16);
    z[zl++] = (unsigned char)(ad >> 8);
    z[zl++] = (unsigned char)ad;
    free(raw);

    unsigned char ihdr[13];
    be32(ihdr, (uint32_t)w);
    be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;

    FILE *f = fopen(path, "wb");
    int bad = -1;
    if (f) {
        static const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
        if (fwrite(sig, 1, sizeof sig, f) == sizeof sig &&
            png_chunk(f, "IHDR", ihdr, sizeof ihdr) == 0 &&
            png_chunk(f, "IDAT", z, zl) == 0 &&
            png_chunk(f, "IEND", NULL, 0) == 0)
            bad = 0;
        if (fclose(f)) bad = -1;
    }
    free(z);
    return bad;
}

/* QOI, the standard encoder: index / run / diff / luma / rgb / rgba */
static int write_qoi(const char *path, int w, int h, const uint32_t *px)
{
    unsigned char head[14] = { 'q', 'o', 'i', 'f' };
    be32(head + 4, (uint32_t)w);
    be32(head + 8, (uint32_t)h);
    head[12] = 4; head[13] = 0;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int bad = fwrite(head, 1, sizeof head, f) == sizeof head ? 0 : -1;
    uint32_t index[64];
    memset(index, 0, sizeof index);
    unsigned char prev[4] = { 0, 0, 0, 255 };
    int run = 0;
    const size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; bad == 0 && i < n; i++) {
        const uint32_t v = px[i];
        const unsigned char c[4] = { (unsigned char)v, (unsigned char)(v >> 8),
                                     (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
        if (!memcmp(c, prev, 4)) {
            run++;
            if (run == 62 || i + 1 == n) {
                unsigned char op = (unsigned char)(0xc0 | (run - 1));
                if (fwrite(&op, 1, 1, f) != 1) bad = -1;
                run = 0;
            }
            continue;
        }
        if (run) {
            unsigned char op = (unsigned char)(0xc0 | (run - 1));
            if (fwrite(&op, 1, 1, f) != 1) bad = -1;
            run = 0;
        }
        const int at = (int)((c[0] * 3 + c[1] * 5 + c[2] * 7 + c[3] * 11) & 63);
        if (!memcmp(index + at, c, 4)) {
            unsigned char op = (unsigned char)at;
            if (fwrite(&op, 1, 1, f) != 1) bad = -1;
        } else {
            unsigned char ops[5];
            memcpy(index + at, c, 4);
            if (c[3] == prev[3]) {
                const int dr = (int)c[0] - prev[0], dg = (int)c[1] - prev[1], db = (int)c[2] - prev[2];
                if (dr >= -2 && dr <= 1 && dg >= -2 && dg <= 1 && db >= -2 && db <= 1) {
                    ops[0] = (unsigned char)(0x40 | ((dr + 2) << 4) | ((dg + 2) << 2) | (db + 2));
                    if (fwrite(ops, 1, 1, f) != 1) bad = -1;
                } else {
                    const int dr_dg = dr - dg, db_dg = db - dg;
                    if (dg >= -32 && dg <= 31 && dr_dg >= -8 && dr_dg <= 7 && db_dg >= -8 && db_dg <= 7) {
                        ops[0] = (unsigned char)(0x80 | (dg + 32));
                        ops[1] = (unsigned char)(((dr_dg + 8) << 4) | (db_dg + 8));
                        if (fwrite(ops, 1, 2, f) != 2) bad = -1;
                    } else {
                        ops[0] = 0xfe; ops[1] = c[0]; ops[2] = c[1]; ops[3] = c[2];
                        if (fwrite(ops, 1, 4, f) != 4) bad = -1;
                    }
                }
            } else {
                ops[0] = 0xff; ops[1] = c[0]; ops[2] = c[1]; ops[3] = c[2]; ops[4] = c[3];
                if (fwrite(ops, 1, 5, f) != 5) bad = -1;
            }
        }
        memcpy(prev, c, 4);
    }
    static const unsigned char end[8] = { 0, 0, 0, 0, 0, 0, 0, 1 };
    if (bad == 0 && fwrite(end, 1, sizeof end, f) != sizeof end) bad = -1;
    if (fclose(f)) bad = -1;
    return bad;
}

void a30_menu_logo(const uint8_t *px, int w, int h, const uint32_t *pal)
{
    static int checked;
    char path[128];
    if (checked || !px || w <= 0 || h <= 0 || !pal) return;
    checked = 1;
    if (getenv("OS_A30_ICON_FORCE") == NULL) {
        snprintf(path, sizeof path, ICON_DIR "/" ICON_NAME ".png");
        if (access(path, F_OK) == 0) return;         /* already there */
    }
    if (mkdir(ICON_DIR, 0777) && errno != EEXIST) return;
    {
        /* twice the sprite's size (243 x 36 -> 486 x 72): the list draws the
           picture about 400 pixels wide, so it comes down, not up.  Pixel 0
           is the sprite's transparent colour, as hud_sprite_px has it. */
        const int sc = 2;
        const int ow = w * sc, oh = h * sc;
        uint32_t *rgba = calloc((size_t)ow * (size_t)oh, sizeof *rgba);
        if (!rgba) return;
        for (int y = 0; y < oh; y++) {
            const uint8_t *row = px + (size_t)(y / sc) * (size_t)w;
            uint32_t *out = rgba + (size_t)y * (size_t)ow;
            for (int x = 0; x < ow; x++) {
                const uint8_t v = row[x / sc];
                if (!v) continue;                      /* transparent */
                const uint32_t c = pal[v];             /* 0xFFRRGGBB */
                const uint32_t r = (c >> 16) & 255u, g = (c >> 8) & 255u, b = c & 255u;
                out[x] = r | (g << 8) | (b << 16) | 0xff000000u;   /* RGBA bytes, low first */
            }
        }
        snprintf(path, sizeof path, ICON_DIR "/" ICON_NAME ".png");
        const int png = write_png(path, ow, oh, rgba);
        snprintf(path, sizeof path, ICON_DIR "/" ICON_NAME ".qoi");
        const int qoi = write_qoi(path, ow, oh, rgba);
        free(rgba);
        fprintf(stderr, "[a30] menu logo: %s%s (%dx%d)\n",
                png ? "png failed" : "png ok", qoi ? ", qoi failed" : ", qoi ok", ow, oh);
    }
}
