/*
 * a30.h - the Miyoo A30 side of the port (build with -DOS_A30=ON).
 *
 * The panel is 480x640 portrait while the game draws 320x200 or 640x400
 * landscape.  a30.c owns the present (scaling to 4:3 and rotating 90
 * degrees), the quit signals, and the message screen shown when the game's
 * files are missing.  Without OS_A30 none of this is compiled in.
 */
#ifndef OS_A30_H
#define OS_A30_H

#ifdef OS_A30
#include <stdint.h>
#include <SDL.h>

/* SIGTERM / SIGINT (the A30 menu ends a program this way) become a clean
   SDL_QUIT, so settings are saved and the launcher gets its exit code. */
void a30_install_signals(void);
int  a30_quit_requested(void);

/* once, after SDL video and the renderer exist */
void a30_init(SDL_Window *win, SDL_Renderer *ren);

/* the picture just expanded into argb (w x h) for texture tex */
void a30_frame(SDL_Texture *tex, const uint32_t *argb, int w, int h);

/* 1: upload the source texture too (the GPU present reads it)
   0: the CPU present reads argb directly; no upload needed */
int  a30_wants_texture(void);

/* clear/copy/present, rotated and scaled into the 480x640 window */
void a30_present(SDL_Renderer *ren);

/* the profiler's game number (1 or 2), for the shared counters */
void a30_perf_game(int game);

/* The first page of the menu (the game chooser) as the spruceOS menu icon:
   palette numbers `fb` (w x h) shown through `pal`, written once to
   ../Imgs/OpenScreamer.png and .qoi.  Made from the game's own picture; no
   artwork is compiled in. */
void a30_menu_icon(const uint8_t *fb, int w, int h, const uint32_t *pal);

/* a message on the panel (missing files, no game); waits for a key or a few
   seconds, then returns.  Usable before the game's own SDL window exists. */
void a30_fatal(const char *text);

#endif /* OS_A30 */
#endif /* OS_A30_H */
