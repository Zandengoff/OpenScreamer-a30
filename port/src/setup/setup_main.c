/*
 * setup_main.c - OpenScreamer's first-run asset extraction for the Miyoo A30.
 *
 * The launcher runs this before the game.  It looks for the original discs
 * (Screamer's ISO, or Screamer 2's BIN/CUE) in the game folder or beside it,
 * shows a menu drawn from the discs' own artwork, copies the data folders the
 * port reads into screamer/ and screamer2/, and turns Screamer 2's CD audio
 * into WAV files in screamer2/music/.  Either game, or both, may be present.
 *
 * Nothing extracted here is stored in the package: every file comes from the
 * user's own disc image, at run time.
 *
 * The menu follows the JGR Portable A30 first-run setup (MIT): a list of
 * choices, a progress bar, a plain failure screen, and a hand-back to the
 * launcher.
 */
#define _GNU_SOURCE 1
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "art.h"
#include "container.h"
#include "iso.h"
#include "ui.h"

#define P 1024
#define MAX_SRC 8

/* the menu wears the SCREAMER logo's own colours: its orange, the darker red
   of its shadow and a warm white, instead of the A30 menu's green */
#define ACCENT   (0xffef772fu)
#define ACCENT_D (0xffa83a10u)
#define ACCENT_L (0xfff3b343u)
#define WHITE    (0xfffff4eau)
#define BLACK    (0xff000000u)
#define RED      (0xffff5c5cu)
#define MUTED    (0xffc9b6a6u)
#define PANEL    (0xa8000000u)

typedef struct {
    char path[P];
    iso_img *img;
    int game;                          /* 1 or 2 */
    int installed;
    int music_tracks;                  /* Screamer 2's CD audio */
} source_t;

typedef struct {
    char src[512];                     /* the image's path, e.g. GFX/MAP1H.DAT */
    char dst[P];
    unsigned long long size;
    int audio;                         /* -1, or an audio track index */
    int keep_existing;                 /* CONFIG: the user's own files stay */
} job;

static source_t g_src[MAX_SRC];
static int g_nsrc;

static job *g_job1, *g_job2, *g_jobmus;
static int g_n1, g_n2, g_nmus;
static unsigned long long g_b1, g_b2, g_bmus;

static pic8 g_bg, g_logo;
static int g_have_bg, g_have_logo;

static ui_t g_ui;

/* ---- small file helpers ------------------------------------------------ */

static int file_exists(const char *path)
{
    struct stat st;
    return !stat(path, &st);
}

static long file_size(const char *path)
{
    struct stat st;
    return stat(path, &st) ? -1 : (long)st.st_size;
}

static int mkdir_p(const char *path)
{
    char tmp[P];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(tmp, 0777) && errno != EEXIST) return -1;
        *p = '/';
    }
    if (mkdir(tmp, 0777) && errno != EEXIST) return -1;
    return 0;
}

static int dir_of(const char *path, char *out, size_t n)
{
    const char *slash = strrchr(path, '/');
    if (!slash) { snprintf(out, n, "."); return 0; }
    size_t len = (size_t)(slash - path);
    if (len >= n) return -1;
    memcpy(out, path, len);
    out[len] = 0;
    return 0;
}

static int make_parent(const char *path)
{
    char dir[P];
    if (dir_of(path, dir, sizeof dir)) return -1;
    return mkdir_p(dir);
}

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void put_le16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
}

/* ---- the discs --------------------------------------------------------- */

static int has_ext(const char *path, const char *ext)
{
    size_t n = strlen(path), m = strlen(ext);
    return n > m && !strcasecmp(path + n - m, ext);
}

static int is_image_name(const char *name)
{
    return has_ext(name, ".iso") || has_ext(name, ".cue") || has_ext(name, ".bin") ||
           has_ext(name, ".img");
}

static int classify(iso_img *img)
{
    iso_ent e;
    if (iso_find(img, "ANIMS/SCENE011.DAT", &e)) return 2;
    if (iso_find(img, "GFX/MAP1H01.DAT", &e)) return 2;
    if (iso_find(img, "GFX/MAP1H.DAT", &e)) return 1;
    if (iso_find(img, "GFX/GRAF.DAT", &e) && iso_find(img, "DATA/MUSIC.DAT", &e)) return 1;
    return 0;
}

static source_t *find_game(int game)
{
    for (int i = 0; i < g_nsrc; i++) if (g_src[i].game == game) return &g_src[i];
    return NULL;
}

static void add_source(const char *path)
{
    char err[192];
    iso_img *img = iso_open(path, err, sizeof err);
    if (!img) {
        fprintf(stderr, "[setup] %s: %s\n", path, err);
        return;
    }
    int game = classify(img);
    if (!game) {
        fprintf(stderr, "[setup] %s: not a Screamer disc image\n", path);
        iso_close(img);
        return;
    }
    source_t *old = find_game(game);
    if (old) {
        /* a cue names its BIN; prefer it over the BIN found on its own */
        if (!(has_ext(path, ".cue") && !has_ext(old->path, ".cue"))) {
            iso_close(img);
            return;
        }
        iso_close(old->img);
        old->img = NULL;
    } else {
        if (g_nsrc >= MAX_SRC) { iso_close(img); return; }
        old = &g_src[g_nsrc++];
    }
    memset(old, 0, sizeof *old);
    snprintf(old->path, sizeof old->path, "%s", path);
    old->img = img;
    old->game = game;
    old->music_tracks = iso_audio_tracks(img);
    fprintf(stderr, "[setup] Screamer%s: %s (%d audio tracks)\n",
            game == 2 ? " 2" : "", path, old->music_tracks);
}

static void scan_dir(const char *dir, int depth, int budget)
{
    if (budget <= 0 || depth > 3) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && budget-- > 0) {
        if (e->d_name[0] == '.') continue;
        char path[P];
        int n = snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (n < 0 || (size_t)n >= sizeof path) continue;
        struct stat st;
        if (lstat(path, &st)) continue;
        if (S_ISREG(st.st_mode)) {
            if (is_image_name(e->d_name)) add_source(path);
        } else if (S_ISDIR(st.st_mode)) {
            scan_dir(path, depth + 1, budget);
        }
    }
    closedir(d);
}

static int game_installed(int game);

static void find_images(void)
{
    if (getenv("OS_SETUP_IMAGE")) { add_source(getenv("OS_SETUP_IMAGE")); return; }
    scan_dir(".", 0, 4000);
    if (g_nsrc) return;
    /* nothing here: look once in the folder above (A30PORTS), and only when a
       game is actually missing, so an installed card is not walked every run */
    if (game_installed(1) && game_installed(2)) return;
    char cwd[P];
    if (getcwd(cwd, sizeof cwd)) {
        char *slash = strrchr(cwd, '/');
        if (slash && slash != cwd) {
            *slash = 0;
            scan_dir(cwd, 0, 2000);
        }
    }
}

/* ---- what is installed -------------------------------------------------- */

static int game_installed(int game)
{
    if (game == 1)
        return file_exists("screamer/DATA/GEN.DAT") &&
               file_exists("screamer/GFX/MAP1H.DAT") &&
               file_exists("screamer/GFX/GRAF.DAT");
    return file_exists("screamer2/DATA/GEN.DAT") &&
           file_exists("screamer2/GFX/MAP1H01.DAT") &&
           file_exists("screamer2/ANIMS/SCENE011.DAT");
}

static void check_installed(source_t *s) { s->installed = game_installed(s->game); }

static int music_present(int number)
{
    static const char *ext[3] = { "ogg", "mp3", "wav" };
    char path[P];
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "screamer2/music/track_%02d.%s", number, ext[i]);
        if (file_exists(path)) return 1;
    }
    return 0;
}

/* ---- what to copy ------------------------------------------------------- */

static void add_job(job **v, int *n, int *cap, const job *j)
{
    if (*n == *cap) {
        int ncap = *cap ? *cap * 2 : 32;
        job *nv = realloc(*v, sizeof **v * (size_t)ncap);
        if (!nv) return;
        *v = nv;
        *cap = ncap;
    }
    (*v)[(*n)++] = *j;
}

typedef struct {
    iso_img *img;
    const char *iso_dir;
    const char *dst_dir;
    job **v;
    int *n, *cap;
    int keep_existing;
    unsigned long long *bytes;
    int depth;
} collect_ctx;

static int collect_cb(void *ctx, const char *name, const iso_ent *ent, int is_dir)
{
    collect_ctx *c = ctx;
    char iso_path[512], dst[P];
    snprintf(iso_path, sizeof iso_path, "%s/%s", c->iso_dir, name);
    snprintf(dst, sizeof dst, "%s/%s", c->dst_dir, name);
    if (is_dir) {
        if (c->depth >= 2) return 0;
        collect_ctx child = *c;
        child.iso_dir = iso_path;
        child.dst_dir = dst;
        child.depth = c->depth + 1;
        iso_list(c->img, iso_path, collect_cb, &child);
        return 0;
    }
    if (c->keep_existing && file_exists(dst)) return 0;
    if (!c->keep_existing && file_size(dst) == (long)ent->size) return 0;
    job j;
    memset(&j, 0, sizeof j);
    snprintf(j.src, sizeof j.src, "%s", iso_path);
    snprintf(j.dst, sizeof j.dst, "%s", dst);
    j.size = ent->size;
    j.audio = -1;
    j.keep_existing = c->keep_existing;
    add_job(c->v, c->n, c->cap, &j);
    *c->bytes += ent->size;
    return 0;
}

static void collect_game(source_t *s, job **v, int *n, unsigned long long *bytes)
{
    static const char *dirs1[] = { "DATA", "GFX", "CONFIG", NULL };
    static const char *dirs2[] = { "DATA", "GFX", "ANIMS", "CONFIG", NULL };
    const char **dirs = s->game == 2 ? dirs2 : dirs1;
    int cap = 0;
    for (int i = 0; dirs[i]; i++) {
        iso_ent e;
        if (!iso_find(s->img, dirs[i], &e) || !e.dir) continue;
        char dst[P];
        snprintf(dst, sizeof dst, "%s/%s", s->game == 2 ? "screamer2" : "screamer", dirs[i]);
        collect_ctx c;
        memset(&c, 0, sizeof c);
        c.img = s->img;
        c.iso_dir = dirs[i];
        c.dst_dir = dst;
        c.v = v;
        c.n = n;
        c.cap = &cap;
        c.keep_existing = !strcmp(dirs[i], "CONFIG");
        c.bytes = bytes;
        iso_list(s->img, dirs[i], collect_cb, &c);
    }
}

static void collect_music(source_t *s, job **v, int *n, unsigned long long *bytes)
{
    if (!s || !s->music_tracks) return;
    int cap = 0;
    for (int i = 0; i < s->music_tracks; i++) {
        const iso_track *t = iso_audio_track(s->img, i);
        if (!t || !t->number || music_present(t->number)) continue;
        job j;
        memset(&j, 0, sizeof j);
        snprintf(j.dst, sizeof j.dst, "screamer2/music/track_%02d.wav", t->number);
        j.size = (t->length & ~3ull) + 44;
        j.audio = i;
        add_job(v, n, &cap, &j);
        *bytes += j.size;
    }
}

/* ---- the menu's own artwork, from the discs ---------------------------- */

static unsigned char *iso_get(iso_img *img, const char *path, size_t *n)
{
    iso_ent e;
    if (!iso_find(img, path, &e) || e.size == 0 || e.size > (32u << 20)) return NULL;
    unsigned char *d = malloc(e.size);
    if (!d) return NULL;
    if (iso_read(img, &e, 0, d, e.size) != (long)e.size) { free(d); return NULL; }
    *n = e.size;
    return d;
}

static void load_art_from(source_t *s)
{
    if (!s || !s->img) return;
    size_t n = 0;
    unsigned char *dat = iso_get(s->img, s->game == 1 ? "GFX/GRAF.DAT" : "GFX/GRAF1.DAT", &n);
    if (!dat) {
        fprintf(stderr, "[setup] no %s in %s\n", s->game == 1 ? "GRAF.DAT" : "GRAF1.DAT",
                iso_name(s->img));
        return;
    }
    if (s->game == 1) {
        size_t pn = 0;
        unsigned char *pcx = dat_get(dat, n, "MENU1L.PCX", &pn);
        if (pcx) {
            g_have_bg = pic_pcx(pcx, pn, &g_bg);
            free(pcx);
        }
        size_t sn = 0;
        unsigned char *spr = dat_get(dat, n, "MENUL.SPR", &sn);
        if (spr && g_have_bg) {
            const unsigned char *px = NULL;
            int w = 0, h = 0;
            if (spr_get(spr, sn, 15, &px, &w, &h)) {         /* the SCREAMER wordmark */
                g_logo.w = w;
                g_logo.h = h;
                g_logo.idx = malloc((size_t)w * (size_t)h);
                if (g_logo.idx) {
                    memcpy(g_logo.idx, px, (size_t)w * (size_t)h);
                    memcpy(g_logo.pal, g_bg.pal, sizeof g_logo.pal);
                    g_have_logo = 1;
                }
            }
            free(spr);
        }
    } else {
        size_t bn = 0;
        unsigned char *bkk = dat_get(dat, n, "LOGOL.BKK", &bn);
        if (bkk) {
            g_have_bg = pic_bkk(bkk, bn, &g_bg);
            free(bkk);
        }
    }
    free(dat);
    fprintf(stderr, "[setup] menu art: backdrop %s, logo %s (from %s)\n",
            g_have_bg ? "yes" : "no", g_have_logo ? "yes" : "no", iso_name(s->img));
}

static void load_art(void)
{
    load_art_from(find_game(1));
    if (!g_have_bg) load_art_from(find_game(2));
}

/* ---- screens ------------------------------------------------------------ */

static void backdrop(void)
{
    if (g_have_bg) ui_pic(&g_ui, 0, 0, UI_W, UI_H, &g_bg, 0);
    else ui_clear(&g_ui, 0xff060906);
    ui_rect(&g_ui, 0, 0, UI_W, UI_H, PANEL);
}

static void chrome(const char *label)
{
    ui_rect(&g_ui, 0, 0, UI_W, 4, ACCENT);
    if (g_have_logo) {
        int w = g_logo.w * 2, h = g_logo.h * 2;
        if (w > UI_W - 32) { w = UI_W - 32; h = g_logo.h * w / g_logo.w; }
        ui_pic(&g_ui, (UI_W - w) / 2, 12, w, h, &g_logo, 1);
    }
    if (label) ui_text(&g_ui, 16, 16, 1, ACCENT, label);
}

static void text_center(int y, int scale, uint32_t color, const char *text)
{
    ui_text_center(&g_ui, y, scale, color, text);
}

static void draw_message(const char *title, const char *line1, const char *line2,
                         const char *prompt)
{
    backdrop();
    chrome("ASSET EXTRACTION");
    text_center(120, 2, RED, title);
    if (line1) text_center(160, 1, WHITE, line1);
    if (line2) text_center(180, 1, MUTED, line2);
    if (prompt) text_center(250, 1, ACCENT, prompt);
    ui_present(&g_ui);
}

static void draw_failure(const char *title, const char *line1, const char *line2)
{
    for (;;) {
        draw_message(title, line1, line2, "A BACK  /  ANY BUTTON TO QUIT");
        unsigned in = ui_input(&g_ui);
        if (in & (UI_QUIT | UI_CONFIRM | UI_CANCEL)) return;
        ui_wait(50);
    }
}

/* ---- progress ----------------------------------------------------------- */

static unsigned long long g_done, g_total;
static uint32_t g_last_progress;
static char g_phase[64], g_current[96];

static void progress_draw(int force)
{
    uint32_t now = ui_ticks();
    if (!force && now - g_last_progress < 120) return;
    g_last_progress = now;
    backdrop();
    chrome("ASSET EXTRACTION");
    unsigned percent = g_total ? (unsigned)(g_done * 100 / g_total) : 0;
    if (percent > 100) percent = 100;
    char line[96];
    text_center(110, 2, WHITE, g_phase);
    snprintf(line, sizeof line, "%u%%", percent);
    text_center(150, 3, ACCENT_L, line);
    int x = 90, y = 210, w = 460, h = 26;
    ui_frame(&g_ui, x, y, w, h, ACCENT_D);
    ui_rect(&g_ui, x + 2, y + 2, (w - 4) * (int)percent / 100, h - 4, ACCENT);
    snprintf(line, sizeof line, "%llu / %llu MB",
             (g_done + 1048575ull) / 1048576ull, (g_total + 1048575ull) / 1048576ull);
    text_center(260, 1, MUTED, line);
    text_center(300, 1, MUTED, g_current);
    ui_present(&g_ui);
}

/* ---- the copies --------------------------------------------------------- */

static int write_wav(source_t *s, const job *j, unsigned char *buf, size_t cap)
{
    const iso_track *t = iso_audio_track(s->img, j->audio);
    if (!t) return -1;
    unsigned long long data = t->length & ~3ull;
    if (make_parent(j->dst)) return -1;
    char tmp[P + 8];
    snprintf(tmp, sizeof tmp, "%s.part", j->dst);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    unsigned char hd[44];
    memcpy(hd, "RIFF", 4);
    put_le32(hd + 4, (uint32_t)(36 + data));
    memcpy(hd + 8, "WAVEfmt ", 8);
    put_le32(hd + 16, 16);
    put_le16(hd + 20, 1);
    put_le16(hd + 22, 2);
    put_le32(hd + 24, 44100);
    put_le32(hd + 28, 176400);
    put_le16(hd + 32, 4);
    put_le16(hd + 34, 16);
    memcpy(hd + 36, "data", 4);
    put_le32(hd + 40, (uint32_t)data);
    int ok = fwrite(hd, 1, sizeof hd, f) == sizeof hd;
    unsigned long long off = 0;
    while (ok && off < data) {
        size_t n = data - off < cap ? (size_t)(data - off) : cap;
        long got = iso_read_audio(s->img, j->audio, off, buf, n);
        if (got <= 0) { ok = 0; break; }
        if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) { ok = 0; break; }
        off += (unsigned long long)got;
        g_done += (unsigned long long)got;
        progress_draw(0);
    }
    if (fclose(f)) ok = 0;
    if (!ok) { remove(tmp); return -1; }
    remove(j->dst);
    if (rename(tmp, j->dst)) { remove(tmp); return -1; }
    g_done += 44;
    return 0;
}

static int copy_job(source_t *s, const job *j, unsigned char *buf, size_t cap)
{
    if (j->audio >= 0) return write_wav(s, j, buf, cap);
    iso_ent e;
    if (!iso_find(s->img, j->src, &e)) return -1;
    if (make_parent(j->dst)) return -1;
    char tmp[P + 8];
    snprintf(tmp, sizeof tmp, "%s.part", j->dst);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = 1;
    unsigned long long off = 0;
    while (ok && off < e.size) {
        size_t n = e.size - off < cap ? (size_t)(e.size - off) : cap;
        long got = iso_read(s->img, &e, (uint32_t)off, buf, n);
        if (got <= 0) { ok = 0; break; }
        if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) { ok = 0; break; }
        off += (unsigned long long)got;
        g_done += (unsigned long long)got;
        progress_draw(0);
    }
    if (fclose(f)) ok = 0;
    if (ok && off != e.size) ok = 0;
    if (!ok) { remove(tmp); return -1; }
    remove(j->dst);
    if (rename(tmp, j->dst)) { remove(tmp); return -1; }
    return 0;
}

static int run_list(source_t *s, job *v, int n, unsigned char *buf, size_t cap)
{
    for (int i = 0; i < n; i++) {
        const char *slash = strrchr(v[i].dst, '/');
        snprintf(g_current, sizeof g_current, "%s", slash ? slash + 1 : v[i].dst);
        progress_draw(1);
        if (copy_job(s, &v[i], buf, cap)) {
            snprintf(g_current, sizeof g_current, "%s: %s", v[i].dst, strerror(errno));
            fprintf(stderr, "[setup] copy failed: %s\n", g_current);
            return -1;
        }
    }
    return 0;
}

/* ---- menu --------------------------------------------------------------- */

enum { IT_GAME, IT_MUSIC, IT_EXTRACT, IT_QUIT };

typedef struct {
    int kind, game, enabled, checked;
    char label[48];
    char detail[80];
} item;

static item g_items[6];
static int g_nitem;

static void add_item(int kind, int game, int enabled, int checked, const char *label,
                     const char *detail)
{
    if (g_nitem >= (int)(sizeof g_items / sizeof g_items[0])) return;
    item *it = &g_items[g_nitem++];
    memset(it, 0, sizeof *it);
    it->kind = kind;
    it->game = game;
    it->enabled = enabled;
    it->checked = checked;
    snprintf(it->label, sizeof it->label, "%s", label);
    snprintf(it->detail, sizeof it->detail, "%s", detail ? detail : "");
}

static void build_menu(void)
{
    g_nitem = 0;
    for (int game = 1; game <= 2; game++) {
        source_t *s = find_game(game);
        if (!s) continue;
        char detail[80];
        if (s->installed) {
            snprintf(detail, sizeof detail, "already installed");
            add_item(IT_GAME, game, 0, 0, game == 2 ? "SCREAMER 2" : "SCREAMER", detail);
        } else {
            unsigned long long bytes = game == 2 ? g_b2 : g_b1;
            snprintf(detail, sizeof detail, "%s  %llu MB", iso_name(s->img),
                     (bytes + 1048575ull) / 1048576ull);
            add_item(IT_GAME, game, 1, 1, game == 2 ? "SCREAMER 2" : "SCREAMER", detail);
        }
    }
    if (g_nmus) {
        char detail[80];
        snprintf(detail, sizeof detail, "%d TRACKS  %llu MB", g_nmus,
                 (g_bmus + 1048575ull) / 1048576ull);
        add_item(IT_MUSIC, 2, 1, 1, "SCREAMER 2 CD MUSIC", detail);
    }
    add_item(IT_EXTRACT, 0, 1, 0, "EXTRACT SELECTED", "");
    add_item(IT_QUIT, 0, 1, 0, "QUIT", "");
}

static void draw_menu(int selected)
{
    backdrop();
    chrome(NULL);
    /* the discs' own wordmark at the top, the port's name under it */
    if (!g_have_logo) {
        text_center(20, 3, WHITE, "OPENSCREAMER");
    }
    text_center(92, 1, ACCENT, "OPENSCREAMER  -  FIRST RUN SETUP");
    if (!g_nsrc)
        text_center(112, 1, RED, "NO GAME DISC IMAGE FOUND");

    int y = 124;
    const int row = 50, gap = 6;
    for (int i = 0; i < g_nitem; i++) {
        const item *it = &g_items[i];
        int h = row;
        int x = 60, w = UI_W - 120;
        int on = selected == i && it->enabled;
        uint32_t bg = on ? ACCENT : (it->enabled ? 0x90000000u : 0x40000000u);
        ui_rect(&g_ui, x, y, w, h, bg);
        ui_frame(&g_ui, x, y, w, h, on ? ACCENT : (it->enabled ? ACCENT_D : 0xff40342cu));
        uint32_t fg = on ? BLACK : (it->enabled ? WHITE : MUTED);
        if (it->kind == IT_GAME || it->kind == IT_MUSIC) {
            char box[8];
            snprintf(box, sizeof box, "[%c]", it->checked ? 'X' : ' ');
            ui_text(&g_ui, x + 14, y + 8, 2, fg, box);
            ui_text(&g_ui, x + 76, y + 6, 2, fg, it->label);
            if (it->detail[0])
                ui_text(&g_ui, x + 76, y + 32, 1,
                        on ? 0xff2a1200u : (it->enabled ? MUTED : 0xff7a6a60u), it->detail);
        } else {
            ui_text(&g_ui, x + 14, y + (h - 16) / 2, 2, fg, it->label);
        }
        y += h + gap;
    }

    if (!g_nsrc) {
        text_center(300, 1, WHITE, "COPY THE ORIGINAL DISC IMAGE INTO THIS FOLDER:");
        text_center(318, 1, MUTED, "SCREAMER.ISO  OR  SCREAM2.BIN + SCREAM2.CUE");
        text_center(336, 1, MUTED, "OR INTO THE FOLDER THAT HOLDS THIS GAME");
    }
    text_center(452, 1, ACCENT, "B SELECT    A BACK    UP/DOWN MOVE");
}

static int any_checked(void)
{
    for (int i = 0; i < g_nitem; i++)
        if (g_items[i].kind != IT_EXTRACT && g_items[i].kind != IT_QUIT &&
            g_items[i].checked && g_items[i].enabled) return 1;
    return 0;
}

static int extract_selected(void)
{
    unsigned long long total = 0;
    for (int i = 0; i < g_nitem; i++) {
        if (!g_items[i].checked || !g_items[i].enabled) continue;
        if (g_items[i].kind == IT_GAME) total += g_items[i].game == 2 ? g_b2 : g_b1;
        if (g_items[i].kind == IT_MUSIC) total += g_bmus;
    }
    if (!total) return 0;

    struct statvfs vfs;
    if (!statvfs(".", &vfs)) {
        unsigned long long freeb = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
        if (freeb < total + (32ull << 20)) {
            char line[160];
            snprintf(line, sizeof line, "NEEDS %llu MB FREE, THE CARD HAS %llu MB",
                     (total + 1048575ull) / 1048576ull, freeb / 1048576ull);
            draw_failure("NOT ENOUGH SPACE", line, "FREE SOME SPACE AND RUN THE EXTRACTION AGAIN");
            return 0;
        }
    }

    g_total = total;
    g_done = 0;
    g_last_progress = 0;
    unsigned char *buf = malloc(256 * 1024);
    if (!buf) { draw_failure("OUT OF MEMORY", NULL, NULL); return 0; }
    int failed = 0;
    for (int i = 0; i < g_nitem && !failed; i++) {
        if (!g_items[i].checked || !g_items[i].enabled) continue;
        source_t *s = find_game(g_items[i].game);
        if (!s) continue;
        if (g_items[i].kind == IT_GAME) {
            snprintf(g_phase, sizeof g_phase, "EXTRACTING SCREAMER%s DATA",
                     g_items[i].game == 2 ? " 2" : "");
            if (run_list(s, g_items[i].game == 2 ? g_job2 : g_job1,
                         g_items[i].game == 2 ? g_n2 : g_n1, buf, 256 * 1024)) failed = 1;
        } else if (g_items[i].kind == IT_MUSIC) {
            snprintf(g_phase, sizeof g_phase, "MAKING THE CD MUSIC FILES");
            if (run_list(s, g_jobmus, g_nmus, buf, 256 * 1024)) failed = 1;
        }
    }
    free(buf);
    if (failed) {
        draw_failure("EXTRACTION FAILED", g_current, "CHECK THE DISC IMAGE AND FREE SPACE");
        return 0;
    }
    g_done = g_total;
    progress_draw(1);
    ui_wait(200);
    draw_message("EXTRACTION COMPLETE", "THE GAME DATA IS READY", "STARTING OPENSCREAMER",
                 NULL);
    ui_wait(1200);
    return 1;
}

/* ---- main --------------------------------------------------------------- */

int main(void)
{
    setvbuf(stderr, NULL, _IOLBF, 0);
    fprintf(stderr, "[setup] OpenScreamer asset extraction\n");

    find_images();
    for (int i = 0; i < g_nsrc; i++) check_installed(&g_src[i]);

    int need = 0;
    for (int i = 0; i < g_nsrc; i++) {
        if (!g_src[i].installed) need = 1;
    }

    source_t *s2 = find_game(2);
    if (s2 && !s2->installed) collect_game(s2, &g_job2, &g_n2, &g_b2);
    source_t *s1 = find_game(1);
    if (s1 && !s1->installed) collect_game(s1, &g_job1, &g_n1, &g_b1);
    /* the CD music is offered with Screamer 2's own data; a card whose data is
       already there is not asked again every launch (OS_SETUP_FORCE does) */
    if (s2 && (!s2->installed || getenv("OS_SETUP_FORCE")))
        collect_music(s2, &g_jobmus, &g_nmus, &g_bmus);
    fprintf(stderr, "[setup] work: Screamer %d files %llu B, Screamer 2 %d files %llu B, music %d files %llu B\n",
            g_n1, g_b1, g_n2, g_b2, g_nmus, g_bmus);

    if (!g_nsrc) {
        if (game_installed(1) || game_installed(2)) {
            if (!getenv("OS_SETUP_FORCE")) {
                fprintf(stderr, "[setup] no disc image, but a game is installed\n");
                return 0;
            }
        }
    } else if (!need && !g_nmus && !getenv("OS_SETUP_FORCE")) {
        fprintf(stderr, "[setup] nothing to extract\n");
        return 0;                        /* the launcher goes straight to the game */
    }

    if (ui_open(&g_ui)) return 1;
    load_art();
    build_menu();

    char shot[P];
    const char *shot_env = getenv("OS_SETUP_SHOT");
    if (shot_env && *shot_env) {
        snprintf(shot, sizeof shot, "%s", shot_env);
        draw_menu(0);
        ui_save_ppm(&g_ui, shot);
        fprintf(stderr, "[setup] wrote %s\n", shot);
        ui_close(&g_ui);
        return 0;
    }

    if (getenv("OS_SETUP_AUTO")) {
        for (int i = 0; i < g_nitem; i++)
            if (g_items[i].kind == IT_GAME || g_items[i].kind == IT_MUSIC)
                g_items[i].checked = g_items[i].enabled;
        int ok = extract_selected();
        ui_close(&g_ui);
        return ok ? 0 : 1;
    }

    if (!g_nsrc) {
        draw_failure("NO GAME DISC IMAGE FOUND",
                     "COPY SCREAMER.ISO OR SCREAM2.BIN + .CUE INTO THIS FOLDER",
                     "OR THE FOLDER THAT HOLDS THIS GAME");
        ui_close(&g_ui);
        return 0;
    }

    int selected = 0;
    for (;;) {
        draw_menu(selected);
        ui_present(&g_ui);
        unsigned in = ui_input(&g_ui);
        if (in & UI_QUIT) break;
        if (in & UI_UP) { selected = (selected + g_nitem - 1) % g_nitem; continue; }
        if (in & UI_DOWN) { selected = (selected + 1) % g_nitem; continue; }
        if (in & UI_CANCEL) break;
        if (!(in & UI_CONFIRM)) { ui_wait(40); continue; }
        item *it = &g_items[selected];
        if (!it->enabled) { ui_wait(60); continue; }
        if (it->kind == IT_QUIT) break;
        if (it->kind == IT_EXTRACT) {
            if (any_checked() && extract_selected()) break;
            continue;
        }
        it->checked = !it->checked;
        ui_wait(80);
    }
    ui_close(&g_ui);
    return 0;
}
