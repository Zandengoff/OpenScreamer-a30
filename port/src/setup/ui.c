/*
 * ui.c - the extractor's screen: SDL2, the A30's quarter turn, input, and a
 * software ARGB surface.  It shares nothing with the game's renderer: this
 * runs before any of the game's data has been extracted.
 */
#define _GNU_SOURCE 1
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../a30_font8x8.h"
#include "ui.h"

#define RGBA(r, g, b)   (0xff000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))
#define RGBA_A(r, g, b, a) ((uint32_t)(a) << 24 | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

static void blend_px(uint32_t *dst, uint32_t src)
{
    unsigned a = src >> 24;
    if (a == 255) { *dst = src; return; }
    if (!a) return;
    unsigned dr = (*dst >> 16) & 255, dg = (*dst >> 8) & 255, db = *dst & 255;
    unsigned sr = (src >> 16) & 255, sg = (src >> 8) & 255, sb = src & 255;
    unsigned r = (sr * a + dr * (255 - a)) / 255;
    unsigned g = (sg * a + dg * (255 - a)) / 255;
    unsigned b = (sb * a + db * (255 - a)) / 255;
    *dst = 0xff000000u | r << 16 | g << 8 | b;
}

int ui_open(ui_t *ui)
{
    memset(ui, 0, sizeof *ui);
    ui->px = calloc((size_t)UI_W * UI_H, sizeof *ui->px);
    if (!ui->px) return -1;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_TIMER) < 0) {
        fprintf(stderr, "[setup] SDL_Init: %s\n", SDL_GetError());
        free(ui->px); ui->px = NULL;
        return -1;
    }
    SDL_DisplayMode mode;
    SDL_zero(mode);
    if (SDL_GetCurrentDisplayMode(0, &mode) != 0) { mode.w = 640; mode.h = 480; }
#ifdef OS_A30
    ui->portrait = 1;                   /* the A30's panel, as the game sees it */
#else
    ui->portrait = mode.h > mode.w;
#endif
    int ww = ui->portrait ? 480 : 640, wh = ui->portrait ? 640 : 480;
    Uint32 flags = SDL_WINDOW_SHOWN;
    if (ui->portrait && !getenv("OS_SETUP_WINDOWED")) flags |= SDL_WINDOW_FULLSCREEN;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
#ifdef OS_A30
    /* the game asks for the GL window its opengles2 renderer needs */
    ui->window = SDL_CreateWindow("OpenScreamer Setup", 0, 0, ww, wh,
                                  flags | SDL_WINDOW_OPENGL);
    if (!ui->window) ui->window = SDL_CreateWindow("OpenScreamer Setup", 0, 0, ww, wh, flags);
#else
    ui->window = SDL_CreateWindow("OpenScreamer Setup", SDL_WINDOWPOS_UNDEFINED,
                                  SDL_WINDOWPOS_UNDEFINED, ww, wh, flags);
#endif
    if (!ui->window) {
        fprintf(stderr, "[setup] window: %s\n", SDL_GetError());
        SDL_Quit(); free(ui->px); ui->px = NULL;
        return -1;
    }
    SDL_Renderer *ren = SDL_CreateRenderer(ui->window, -1,
                                           SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(ui->window, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) {
        SDL_DestroyWindow(ui->window);
        ui->window = SDL_CreateWindow("OpenScreamer Setup", 0, 0, ww, wh,
                                      getenv("OS_SETUP_WINDOWED") ? 0 : flags);
        ren = ui->window ? SDL_CreateRenderer(ui->window, -1, SDL_RENDERER_SOFTWARE) : NULL;
    }
    if (!ren) {
        fprintf(stderr, "[setup] renderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(ui->window); SDL_Quit(); free(ui->px); ui->px = NULL;
        return -1;
    }
    ui->renderer = ren;
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(ren, &info) == 0)
        fprintf(stderr, "[setup] renderer %s (%s)\n", info.name,
                (info.flags & SDL_RENDERER_ACCELERATED) ? "accelerated" : "software");
    ui->texture = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, UI_W, UI_H);
    if (!ui->texture) {
        fprintf(stderr, "[setup] texture: %s\n", SDL_GetError());
        SDL_DestroyRenderer(ren); SDL_DestroyWindow(ui->window); SDL_Quit();
        free(ui->px); ui->px = NULL;
        return -1;
    }
    if (SDL_NumJoysticks() > 0) {
        ui->pad = SDL_JoystickOpen(0);
        if (ui->pad) fprintf(stderr, "[setup] joystick: %s\n", SDL_JoystickName((SDL_Joystick *)ui->pad));
    }
    ui->keys = !ui->portrait || getenv("OS_SETUP_KEYS");
    SDL_ShowCursor(SDL_DISABLE);
    SDL_DisableScreenSaver();
    return 0;
}

void ui_close(ui_t *ui)
{
    if (!ui) return;
    if (ui->pad) SDL_JoystickClose((SDL_Joystick *)ui->pad);
    if (ui->texture) SDL_DestroyTexture((SDL_Texture *)ui->texture);
    if (ui->renderer) SDL_DestroyRenderer((SDL_Renderer *)ui->renderer);
    if (ui->window) SDL_DestroyWindow((SDL_Window *)ui->window);
    if (ui->px) free(ui->px);
    SDL_Quit();
    memset(ui, 0, sizeof *ui);
}

void ui_present(ui_t *ui)
{
    SDL_Renderer *ren = ui->renderer;
    SDL_Texture *tex = ui->texture;
    if (!ren || !tex) return;
    SDL_UpdateTexture(tex, NULL, ui->px, UI_W * (int)sizeof(uint32_t));
    SDL_RenderClear(ren);
    if (ui->portrait) {
        /* the landscape 640x480 surface turned a quarter turn, as the game */
        SDL_Rect dst = { (480 - 640) / 2, (640 - 480) / 2, 640, 480 };
        const char *rot = getenv("OS_SETUP_ROTATE");
        double angle = rot && *rot ? atof(rot) : -90.0;
        SDL_RenderCopyEx(ren, tex, NULL, &dst, angle, NULL, SDL_FLIP_NONE);
    } else {
        SDL_RenderCopy(ren, tex, NULL, NULL);
    }
    SDL_RenderPresent(ren);
}

static unsigned held(ui_t *ui)
{
    SDL_Event ev;
    unsigned b = 0;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) ui->quit = 1;
        if (ui->keys && ev.type == SDL_KEYDOWN && !ev.key.repeat) {
            switch (ev.key.keysym.sym) {
            case SDLK_ESCAPE: ui->quit = 1; break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                ui->latch |= UI_CONFIRM; break;
            case SDLK_BACKSPACE: ui->latch |= UI_CANCEL; break;
            case SDLK_UP: ui->latch |= UI_UP; break;
            case SDLK_DOWN: ui->latch |= UI_DOWN; break;
            default: break;
            }
        }
    }
    if (ui->keys) {
        const Uint8 *k = SDL_GetKeyboardState(NULL);
        if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_KP_ENTER] || k[SDL_SCANCODE_SPACE]) b |= UI_CONFIRM;
        if (k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_BACKSPACE]) b |= UI_CANCEL;
        if (k[SDL_SCANCODE_UP]) b |= UI_UP;
        if (k[SDL_SCANCODE_DOWN]) b |= UI_DOWN;
    }
    SDL_Joystick *pad = ui->pad;
    if (pad) {
        int nb = SDL_JoystickNumButtons(pad);
        /* the A30's buttons as the game reads them: 1 is the bottom (B,
           confirm), 0 the right-hand one (A, back); 7 is START */
        if (nb > 0 && SDL_JoystickGetButton(pad, 0)) b |= UI_CANCEL;
        if (nb > 1 && SDL_JoystickGetButton(pad, 1)) b |= UI_CONFIRM;
        if (nb > 7 && SDL_JoystickGetButton(pad, 7)) b |= UI_CONFIRM;
        if (nb > 11 && SDL_JoystickGetButton(pad, 11)) b |= UI_UP;
        if (nb > 12 && SDL_JoystickGetButton(pad, 12)) b |= UI_DOWN;
        if (SDL_JoystickNumHats(pad) > 0) {
            Uint8 hat = SDL_JoystickGetHat(pad, 0);
            if (hat & SDL_HAT_UP) b |= UI_UP;
            if (hat & SDL_HAT_DOWN) b |= UI_DOWN;
        }
        if (SDL_JoystickNumAxes(pad) >= 2) {
            int x = SDL_JoystickGetAxis(pad, 0), y = SDL_JoystickGetAxis(pad, 1);
            if (y < -20000) b |= UI_UP;
            if (y > 20000) b |= UI_DOWN;
            (void)x;
        }
    }
    return b;
}

unsigned ui_input(ui_t *ui)
{
    unsigned now = held(ui);
    unsigned pressed = (now & ~ui->prev) | ui->latch;
    ui->latch = 0;
    ui->prev = now;
    if (ui->quit) { ui->quit = 0; pressed |= UI_QUIT; }
    return pressed;
}

void ui_wait(int ms) { if (ms > 0) SDL_Delay((Uint32)ms); }
uint32_t ui_ticks(void) { return SDL_GetTicks(); }

void ui_clear(ui_t *ui, uint32_t color)
{
    for (size_t i = 0; i < (size_t)UI_W * UI_H; i++) ui->px[i] = color;
}

void ui_rect(ui_t *ui, int x, int y, int w, int h, uint32_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; yy++) {
        uint32_t *row = ui->px + (size_t)yy * UI_W + x;
        for (int xx = 0; xx < w; xx++) blend_px(&row[xx], color);
    }
}

void ui_frame(ui_t *ui, int x, int y, int w, int h, uint32_t color)
{
    ui_rect(ui, x, y, w, 1, color);
    ui_rect(ui, x, y + h - 1, w, 1, color);
    ui_rect(ui, x, y, 1, h, color);
    ui_rect(ui, x + w - 1, y, 1, h, color);
}

int ui_text_w(const char *text, int scale)
{
    int n = 0;
    while (text && *text++) n++;
    return n * 8 * scale;
}

void ui_text(ui_t *ui, int x, int y, int scale, uint32_t color, const char *text)
{
    if (scale < 1) scale = 1;
    int cx = x;
    for (const char *p = text; p && *p; p++) {
        unsigned ch = (unsigned char)*p;
        if (ch >= 128) ch = '?';
        const unsigned char *glyph = a30_font8x8[ch];
        for (int r = 0; r < 8; r++) {
            unsigned bits = glyph[r];
            if (!bits) continue;
            for (int c = 0; c < 8; c++) {
                if (!(bits & (1u << c))) continue;
                int px = cx + c * scale, py = y + r * scale;
                ui_rect(ui, px + 1, py + 1, scale, scale, RGBA_A(0, 0, 0, 160));
                ui_rect(ui, px, py, scale, scale, color);
            }
        }
        cx += 8 * scale;
    }
}

void ui_text_center(ui_t *ui, int y, int scale, uint32_t color, const char *text)
{
    ui_text(ui, (UI_W - ui_text_w(text, scale)) / 2, y, scale, color, text);
}

void ui_pic(ui_t *ui, int x, int y, int dw, int dh, const pic8 *pic, int skip0)
{
    if (!pic || !pic->idx || pic->w <= 0 || pic->h <= 0 || dw <= 0 || dh <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + dw > UI_W ? UI_W : x + dw;
    int y1 = y + dh > UI_H ? UI_H : y + dh;
    for (int yy = y0; yy < y1; yy++) {
        int sy = (yy - y) * pic->h / dh;
        if (sy < 0) sy = 0;
        if (sy >= pic->h) sy = pic->h - 1;
        const unsigned char *row = pic->idx + (size_t)sy * (size_t)pic->w;
        uint32_t *out = ui->px + (size_t)yy * UI_W;
        for (int xx = x0; xx < x1; xx++) {
            int sx = (xx - x) * pic->w / dw;
            if (sx < 0) sx = 0;
            if (sx >= pic->w) sx = pic->w - 1;
            unsigned v = row[sx];
            if (skip0 && !v) continue;
            out[xx] = pic->pal[v];
        }
    }
}

int ui_save_ppm(const ui_t *ui, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", UI_W, UI_H);
    for (int i = 0; i < UI_W * UI_H; i++) {
        uint32_t c = ui->px[i];
        unsigned char rgb[3] = { (unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c };
        if (fwrite(rgb, 1, 3, f) != 3) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}
