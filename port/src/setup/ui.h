/*
 * ui.h - the extractor's own small screen: an RGBA surface, SDL present,
 * input, rectangles, the 8x8 font and pictures decoded from the discs.
 */
#ifndef OS_SETUP_UI_H
#define OS_SETUP_UI_H

#include <stdint.h>

#include "art.h"

#define UI_W 640
#define UI_H 480

enum {
    UI_CONFIRM = 1,
    UI_CANCEL  = 2,
    UI_UP      = 4,
    UI_DOWN    = 8,
    UI_QUIT    = 16
};

typedef struct {
    void *window;
    void *renderer;
    void *texture;
    void *pad;
    uint32_t *px;                       /* 640 x 480, 0xAARRGGBB */
    int portrait;
    int keys;                           /* keyboard input (desktop checks) */
    unsigned prev, latch;
    int quit;
} ui_t;

int  ui_open(ui_t *ui);
void ui_close(ui_t *ui);
void ui_present(ui_t *ui);
unsigned ui_input(ui_t *ui);
void ui_wait(int ms);
uint32_t ui_ticks(void);

void ui_clear(ui_t *ui, uint32_t color);
void ui_rect(ui_t *ui, int x, int y, int w, int h, uint32_t color);
void ui_frame(ui_t *ui, int x, int y, int w, int h, uint32_t color);
void ui_text(ui_t *ui, int x, int y, int scale, uint32_t color, const char *text);
int  ui_text_w(const char *text, int scale);
void ui_text_center(ui_t *ui, int y, int scale, uint32_t color, const char *text);

/* A palette picture, scaled (nearest) to dw x dh; index 0 is transparent when
   `skip0` is set. */
void ui_pic(ui_t *ui, int x, int y, int dw, int dh, const pic8 *pic, int skip0);

/* One frame as a PPM (for the desktop checks). */
int ui_save_ppm(const ui_t *ui, const char *path);

#endif
