/*
 * a30.c - the Miyoo A30 present, quit handling and message screen.
 *
 * The A30's panel is 480x640 portrait; the game draws a 320x200 or 640x400
 * landscape picture that was always meant to be seen 4:3.  The present scales
 * it to 640x480 and turns it a quarter turn into the portrait window.  The
 * GPU (SDL's opengles2 renderer on the Mali) does both in one SDL_RenderCopyEx;
 * a CPU path (palette-expanded pixels already in hand) does the same thing if
 * the renderer is software or OS_A30_PRESENT=cpu says so.
 *
 * OS_A30_ROTATE may be 90, -90, 270 (the default -90, as the other A30 ports
 * present), or 0 / 180 for a desktop check.  The CPU path supports the two
 * quarter turns.
 */
#define _GNU_SOURCE 1
#include <SDL.h>
#include <execinfo.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#include "port.h"
#include "a30.h"
#include "a30_font8x8.h"

#define A30_W 480
#define A30_H 640

enum { A30_GPU, A30_CPU };

static volatile sig_atomic_t g_quit;
static int g_mode = A30_GPU;
static int g_rot = -90;
static int g_vsync;
static SDL_Texture *g_tex;
static const uint32_t *g_src;
static int g_w, g_h;

/* the CPU present's 480x640 canvas (1.2 MB; refilled every picture) */
static uint32_t g_canvas[A30_W * A30_H];

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
    /* the A30 menu waits for the program to end.  If the part is stuck (or
       just slow to notice), end it after a few seconds anyway. */
    alarm(5);
}

static void on_alarm(int sig)
{
    (void)sig;
    _exit(0);
}

int g_a30_menu_page, g_a30_menu_sel, g_a30_menu_n;

/* A crash leaves what happened in log.txt: signal, address, registers and a
   backtrace (the binary is linked with -rdynamic, so the names are there). */
static void on_crash(int sig, siginfo_t *info, void *ctx)
{
    ucontext_t *uc = (ucontext_t *)ctx;
    unsigned long pc = 0, lr = 0, sp = 0;
#if defined(__arm__)
    if (uc) {
        pc = (unsigned long)uc->uc_mcontext.arm_pc;
        lr = (unsigned long)uc->uc_mcontext.arm_lr;
        sp = (unsigned long)uc->uc_mcontext.arm_sp;
    }
#endif
    dprintf(2, "\n[a30] FATAL signal %d addr=%p pc=%08lx lr=%08lx sp=%08lx\n",
            sig, info ? info->si_addr : NULL, pc, lr, sp);
    dprintf(2, "[a30] menu page=%d sel=%d n=%d\n",
            g_a30_menu_page, g_a30_menu_sel, g_a30_menu_n);
    {
        void *bt[32];
        const int n = backtrace(bt, 32);
        backtrace_symbols_fd(bt, n, 2);
    }
    _exit(128 + sig);
}

void a30_install_signals(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;                       /* no SA_RESTART: a blocking read can end */
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_alarm;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGALRM, &sa, NULL);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}

int a30_quit_requested(void) { return g_quit != 0; }

void a30_init(SDL_Window *win, SDL_Renderer *ren)
{
    SDL_RendererInfo info;
    SDL_DisplayMode mode;
    int ww = 0, wh = 0;
    const char *driver = SDL_GetCurrentVideoDriver();
    const char *pres = getenv("OS_A30_PRESENT");
    const char *rot = getenv("OS_A30_ROTATE");

    a30_install_signals();
    SDL_ShowCursor(SDL_DISABLE);

    if (rot && *rot) {
        g_rot = atoi(rot);
        if (g_rot == 270) g_rot = -90;
        if (g_rot != 90 && g_rot != -90 && g_rot != 0 && g_rot != 180) g_rot = -90;
    }
    if (win) SDL_GetWindowSize(win, &ww, &wh);
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0)
        printf("[a30] display %dx%d @ %d Hz\n", mode.w, mode.h, mode.refresh_rate > 0 ? mode.refresh_rate : 0);
    printf("[a30] video driver %s, window %dx%d\n", driver ? driver : "?", ww, wh);

    if (ren && SDL_GetRendererInfo(ren, &info) == 0) {
        printf("[a30] renderer %s (%s), vsync %s\n", info.name,
               (info.flags & SDL_RENDERER_ACCELERATED) ? "accelerated" : "software",
               (info.flags & SDL_RENDERER_PRESENTVSYNC) ? "on" : "not given");
        g_vsync = (info.flags & SDL_RENDERER_PRESENTVSYNC) &&
                  (info.flags & SDL_RENDERER_ACCELERATED);
        g_mode = (info.flags & SDL_RENDERER_ACCELERATED) && strcmp(info.name, "software") ? A30_GPU : A30_CPU;
    } else {
        g_vsync = 0;
        g_mode = A30_CPU;
    }
    if (pres && !strcmp(pres, "cpu")) g_mode = A30_CPU;
    if (pres && !strcmp(pres, "gpu")) g_mode = A30_GPU;
    if (g_mode == A30_CPU && g_rot != 90 && g_rot != -90) {
        printf("[a30] cpu present: only quarter turns; using -90\n");
        g_rot = -90;
    }
    printf("[a30] present: %s, rotation %d degrees\n", g_mode == A30_GPU ? "gpu" : "cpu", g_rot);
    fflush(stdout);
}

void a30_frame(SDL_Texture *tex, const uint32_t *argb, int w, int h)
{
    g_tex = tex;
    g_src = argb;
    g_w = w;
    g_h = h;
}

int a30_wants_texture(void) { return g_mode == A30_GPU; }

/* no vsync from the driver: hold the picture to about 60 a second */
static void pace(void)
{
    static Uint32 next;
    Uint32 now;
    if (g_vsync) return;
    now = SDL_GetTicks();
    if (!next || (Sint32)(now - next) > 100) next = now;
    next += 16;
    if ((Sint32)(next - now) > 0) SDL_Delay(next - now);
}

static void cpu_present(SDL_Renderer *ren)
{
    SDL_Texture *out = os_slot(4);
    int sy[480];
    if (!g_src || g_w < 1 || g_h < 1) return;
    if (!out) {
        out = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, A30_W, A30_H);
        os_slot_set(4, out);
    }
    if (!out) return;
    for (int i = 0; i < 480; i++) sy[i] = i * g_h / 480;

    if (g_rot < 0) {
        /* quarter turn: landscape x runs up the panel, landscape y across it */
        for (int oy = 0; oy < A30_H; oy++) {
            const int lx = 639 - oy;
            const int sx = lx * g_w / 640;
            uint32_t *row = g_canvas + (size_t)oy * A30_W;
            const uint32_t *col = g_src + sx;
            for (int ox = 0; ox < A30_W; ox++)
                row[ox] = col[(size_t)sy[ox] * g_w];
        }
    } else {
        for (int oy = 0; oy < A30_H; oy++) {
            const int lx = oy;
            const int sx = lx * g_w / 640;
            uint32_t *row = g_canvas + (size_t)oy * A30_W;
            const uint32_t *col = g_src + sx;
            for (int ox = 0; ox < A30_W; ox++) {
                const int ly = (479 - ox) * g_h / 480;
                row[ox] = col[(size_t)ly * g_w];
            }
        }
    }
    SDL_UpdateTexture(out, NULL, g_canvas, A30_W * (int)sizeof(uint32_t));
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, out, NULL, NULL);
    SDL_RenderPresent(ren);
    pace();
}

void a30_present(SDL_Renderer *ren)
{
    if (!ren) return;
    if (g_mode == A30_CPU || !g_tex || !g_src) { cpu_present(ren); return; }
    {
        /* the landscape 640x480 rectangle, centred in the 480x640 window,
           turned a quarter turn about its own centre */
        SDL_Rect dst;
        dst.x = (A30_W - 640) / 2;
        dst.y = (A30_H - 480) / 2;
        dst.w = 640;
        dst.h = 480;
        SDL_RenderClear(ren);
        SDL_RenderCopyEx(ren, g_tex, NULL, &dst, (double)g_rot, NULL, SDL_FLIP_NONE);
        SDL_RenderPresent(ren);
        pace();
    }
}

/* ---- the message screen ------------------------------------------------- */

static void put_char(uint32_t *buf, int x, int y, int scale, unsigned ch, uint32_t color)
{
    const unsigned char *glyph;
    if (ch < 32 || ch > 127) ch = '?';
    glyph = a30_font8x8[ch];
    for (int r = 0; r < 8; r++) {
        const unsigned bits = glyph[r];
        for (int c = 0; c < 8; c++) {
            if (!(bits & (1u << c))) continue;
            for (int yy = 0; yy < scale; yy++)
                for (int xx = 0; xx < scale; xx++) {
                    const int px = x + c * scale + xx, py = y + r * scale + yy;
                    if (px >= 0 && py >= 0 && px < A30_W && py < A30_H)
                        buf[(size_t)py * A30_W + px] = color;
                }
        }
    }
}

static void put_text(uint32_t *buf, int x, int y, int scale, const char *s, uint32_t color)
{
    for (; *s; s++, x += 8 * scale) put_char(buf, x, y, scale, (unsigned char)*s, color);
}

/* write `text` (newlines respected) inside `cols` columns; returns the next row */
static int put_wrapped(uint32_t *buf, int x, int y, int scale, int cols, const char *text,
                       uint32_t color, int line, int rows)
{
    while (*text && rows > 0) {
        int n = 0, at = 0;
        if (*text == '\n') { text++; y += line; rows--; continue; }
        while (text[n] && text[n] != '\n' && n < cols) n++;
        if (text[n] && text[n] != '\n') {              /* cut at the last space that fits */
            int cut = n;
            while (cut > 0 && text[cut] != ' ') cut--;
            if (cut > 0) n = cut;
        }
        for (at = 0; at < n; at++) put_char(buf, x + at * 8 * scale, y, scale, (unsigned char)text[at], color);
        text += n;
        while (*text == ' ') text++;
        y += line;
        rows--;
    }
    return y;
}

static void message_screen(const char *text)
{
    uint32_t *buf;
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL;
    SDL_GameController *pad = NULL;
    Uint32 start, last = 0;
    int scale = 2, line = 18;
    int body_x = 20, body_y = 120;
    int cols = (A30_W - 2 * body_x) / (8 * scale);

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "[a30] message screen: %s\n", SDL_GetError());
        return;
    }
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0) {
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            if (SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); break; }
    }
    win = SDL_CreateWindow("OpenScreamer", 0, 0, A30_W, A30_H,
                           getenv("OS_A30_WINDOWED") ? 0 : SDL_WINDOW_FULLSCREEN);
    if (win) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (win && !ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (ren) tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, A30_W, A30_H);
    buf = (uint32_t *)SDL_malloc((size_t)A30_W * A30_H * sizeof *buf);
    if (!buf || !tex) {
        fprintf(stderr, "[a30] message screen unavailable: %s\n", SDL_GetError());
        if (buf) SDL_free(buf);
        if (tex) SDL_DestroyTexture(tex);
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        if (pad) SDL_GameControllerClose(pad);
        SDL_Quit();
        return;
    }

    for (int i = 0; i < A30_W * A30_H; i++) buf[i] = 0x00101820u;
    for (int y = 0; y < 6; y++) {
        for (int x = 0; x < A30_W; x++) buf[(size_t)y * A30_W + x] = 0x00e0a020u;
        for (int x = 0; x < A30_W; x++) buf[(size_t)(A30_H - 1 - y) * A30_W + x] = 0x00e0a020u;
    }
    {
        const char *title = "OPENSCREAMER";
        int tw = (int)strlen(title) * 8 * 3;
        put_text(buf, (A30_W - tw) / 2, 38, 3, title, 0x00ffd860u);
        put_text(buf, (A30_W - (int)strlen("MIYOO A30") * 8 * 2) / 2, 78, 2, "MIYOO A30", 0x0090a8b0u);
    }
    put_wrapped(buf, body_x, body_y, scale, cols, text, 0x00e8e8e8u, line, 24);
    put_text(buf, body_x, A30_H - 46, scale, "PRESS ANY BUTTON", 0x00ffd860u);

    /* show it once; a game controller is not needed for the message to work */
    last = SDL_GetTicks();
    start = last;
    SDL_UpdateTexture(tex, NULL, buf, A30_W * (int)sizeof(uint32_t));
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONDOWN ||
                e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_JOYBUTTONDOWN) goto done;
        }
        if (a30_quit_requested()) break;
        if (SDL_GetTicks() - start > 12000) break;
        SDL_Delay(50);
    }
done:
    SDL_free(buf);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    if (pad) SDL_GameControllerClose(pad);
    SDL_Quit();
}

void a30_fatal(const char *text)
{
    printf("[a30] fatal: %s\n", text ? text : "");
    fflush(stdout);
    message_screen(text ? text : "OpenScreamer cannot start.");
}
