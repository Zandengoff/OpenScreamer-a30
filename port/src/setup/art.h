/*
 * art.h - the few picture formats the extractor's menu needs from the discs.
 *
 * PCX (Screamer's 320 x 200 menu backdrop), BKK (Screamer 2's 320 x 200
 * backdrop: 24-byte header, pixels, 768-byte palette) and SPR (the shared
 * sprite sheet).  Everything is palette numbers plus the palette; the UI does
 * the drawing.
 */
#ifndef OS_SETUP_ART_H
#define OS_SETUP_ART_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int w, h;
    unsigned char *idx;                 /* w * h palette numbers */
    uint32_t pal[256];                  /* 0xAARRGGBB */
} pic8;

int  pic_pcx(const unsigned char *d, size_t n, pic8 *out);
int  pic_bkk(const unsigned char *d, size_t n, pic8 *out);
void pic_free(pic8 *p);

/* A sprite's pixels (w * h palette numbers) inside an SPR sheet; the palette
   is the sheet's own, supplied by the caller. */
int spr_get(const unsigned char *d, size_t n, int index, const unsigned char **px,
            int *w, int *h);

#endif
