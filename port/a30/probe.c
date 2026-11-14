/*
 * probe.c - a tiny check of the A30 present without the game or its data.
 *
 * Build (host, for the rotation/scaling check):
 *   cc -DOS_A30 -DOS_PORT_IMPL -I port/src port/a30/probe.c port/src/a30.c \
 *      $(pkg-config --cflags --libs sdl2) -lm -o probe
 *   OS_A30_PRESENT=cpu SDL_VIDEODRIVER=dummy ./probe 320
 *
 * It draws a source picture with a marked top/left, presents it through
 * a30.c and writes probe_src.ppm and probe_out.ppm.  Not part of the game.
 */
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "a30.h"

static void *g_slots[16];
void *os_slot(int id) { return g_slots[id & 15]; }
void os_slot_set(int id, void *p) { g_slots[id & 15] = p; }

static void write_ppm(const char *path, const uint32_t *p, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        uint32_t v = p[i];
        unsigned char rgb[3] = { (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void pattern(uint32_t *p, int w, int h)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c;
            if (x < w / 2 && y < h / 2) c = 0x00d03030;          /* top-left red */
            else if (x >= w / 2 && y < h / 2) c = 0x0030d030;    /* top-right green */
            else if (x < w / 2) c = 0x003030d0;                  /* bottom-left blue */
            else c = 0x00d0d030;                                 /* bottom-right yellow */
            if (x < 4 || y < 4) c = 0x00ffffff;                  /* the top-left edges */
            /* an F: the top arm is long, the middle arm shorter, the stem down */
            if ((x > w / 2 - 8 && x < w / 2 + 2 && y > h / 2 - 20 && y < h / 2 + 20) ||
                (x > w / 2 - 8 && x < w / 2 + 30 && y > h / 2 - 20 && y < h / 2 - 10) ||
                (x > w / 2 - 8 && x < w / 2 + 20 && y > h / 2 - 2 && y < h / 2 + 8))
                c = 0x00000000;
            p[y * w + x] = c;
        }
}

int main(int argc, char **argv)
{
    int w = argc > 1 ? atoi(argv[1]) : 320;
    int h = (argc > 2) ? atoi(argv[2]) : (w == 640 ? 400 : 200);
    uint32_t *src, *out;
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;

    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    win = SDL_CreateWindow("a30 probe", 0, 0, 480, 640, SDL_WINDOW_HIDDEN);
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1; }
    a30_init(win, ren);

    src = (uint32_t *)malloc((size_t)w * h * 4);
    out = (uint32_t *)malloc((size_t)480 * 640 * 4);
    if (!src || !out) return 1;
    pattern(src, w, h);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!tex) { fprintf(stderr, "texture: %s\n", SDL_GetError()); return 1; }
    SDL_UpdateTexture(tex, NULL, src, w * 4);
    a30_frame(tex, src, w, h);
    a30_present(ren);
    if (SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, out, 480 * 4) != 0)
        fprintf(stderr, "read: %s\n", SDL_GetError());
    write_ppm("probe_src.ppm", src, w, h);
    write_ppm("probe_out.ppm", out, 480, 640);
    printf("wrote probe_src.ppm (%dx%d), probe_out.ppm (480x640)\n", w, h);
    return 0;
}
