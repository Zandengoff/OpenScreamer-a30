/*
 * iso.c - ISO9660 and BIN/CUE reading for the A30 first-run extractor.
 *
 * A plain .iso is read 2048 bytes a sector.  A .bin is read through its .cue
 * when one is beside it: the data track's mode gives the physical sector size
 * (MODE1/2352 here, so the 2048 user bytes start 16 bytes into each sector)
 * and the cue's audio tracks give the CD music's byte ranges.  Without a cue
 * the .bin is sniffed for a MODE1/2352 filesystem.
 */
#define _GNU_SOURCE 1
#define _FILE_OFFSET_BITS 64
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "iso.h"

#define ISO_PATH 1024

struct iso_img {
    FILE *f;
    char path[ISO_PATH];
    char name[256];
    int  sector;                        /* physical bytes a sector */
    int  dataoff;                       /* where the 2048 user bytes start */
    unsigned long long data_start;      /* byte offset of sector 0 */
    unsigned long long data_bytes;      /* the volume's data area */
    uint32_t root_lba, root_size;
    int  ntrack;
    iso_track track[32];
    int  from_cue;
};

/* ---- small helpers ---------------------------------------------------- */

static int has_ext(const char *path, const char *ext)
{
    size_t n = strlen(path), m = strlen(ext);
    return n > m && !strcasecmp(path + n - m, ext);
}

static void base_name(const char *path, char *out, size_t n)
{
    const char *slash = strrchr(path, '/');
    snprintf(out, n, "%s", slash ? slash + 1 : path);
}

/* the folder a path is in (for a cue's relative FILE) */
static void dir_name(const char *path, char *out, size_t n)
{
    const char *slash = strrchr(path, '/');
    if (!slash) { snprintf(out, n, "."); return; }
    size_t len = (size_t)(slash - path);
    if (len >= n) len = n - 1;
    memcpy(out, path, len);
    out[len] = 0;
}

static int read_at(iso_img *img, unsigned long long at, void *dst, size_t n)
{
    if (!img->f) return -1;
    if (fseeko(img->f, (off_t)at, SEEK_SET)) return -1;
    return fread(dst, 1, n, img->f) == n ? 0 : -1;
}

static int user_sector(iso_img *img, uint32_t lba, void *dst)
{
    return read_at(img, img->data_start + (unsigned long long)lba * (unsigned)img->sector
                          + (unsigned)img->dataoff, dst, 2048);
}

/* ---- ISO9660 ---------------------------------------------------------- */

static void record_name(const unsigned char *rec, char *out, size_t n)
{
    int nl = rec[32], j = 0;
    for (int i = 0; i < nl && j < (int)n - 1; i++) {
        char c = (char)rec[33 + i];
        if (c == ';') break;                  /* version suffix */
        out[j++] = c;
    }
    out[j] = 0;
}

typedef int (*dir_fn)(void *ctx, const char *name, const iso_ent *ent, int is_dir);

static int dir_walk(iso_img *img, uint32_t lba, uint32_t size, dir_fn fn, void *ctx)
{
    if (size == 0 || size > (32u << 20)) return 0;
    unsigned char *buf = malloc(size);
    if (!buf) return 0;
    uint32_t got = 0;
    while (got < size) {
        uint32_t left = size - got, want = left < 2048 ? left : 2048;
        if (user_sector(img, lba + got / 2048, buf + got)) break;
        got += want;
    }
    uint32_t p = 0;
    while (p < got) {
        unsigned len = buf[p];
        if (!len) {                       /* the rest of this sector is padding */
            p = (p / 2048 + 1) * 2048;
            continue;
        }
        if (p + len > got || len < 34) break;
        const unsigned char *rec = buf + p;
        /* the ISO9660 "." and ".." records are the byte 0x00 and 0x01 */
        if (rec[32] == 1 && (rec[33] == 0 || rec[33] == 1)) { p += len; continue; }
        char name[256];
        record_name(rec, name, sizeof name);
        if (name[0] && strcmp(name, ".") && strcmp(name, "..")) {
            iso_ent e;
            e.lba = (uint32_t)rec[2] | (uint32_t)rec[3] << 8 | (uint32_t)rec[4] << 16 | (uint32_t)rec[5] << 24;
            e.size = (uint32_t)rec[10] | (uint32_t)rec[11] << 8 | (uint32_t)rec[12] << 16 | (uint32_t)rec[13] << 24;
            e.dir = (rec[25] & 2) != 0;
            if (fn(ctx, name, &e, e.dir)) break;
        }
        p += len;
    }
    free(buf);
    return 1;
}

struct take_ent { const char *want; iso_ent *out; int found; };

static int take_cb(void *ctx, const char *name, const iso_ent *ent, int is_dir)
{
    (void)is_dir;
    struct take_ent *t = ctx;
    if (strcasecmp(name, t->want)) return 0;
    *t->out = *ent;
    t->found = 1;
    return 1;
}

static int dir_find(iso_img *img, uint32_t lba, uint32_t size, const char *name, iso_ent *out)
{
    struct take_ent t = { name, out, 0 };
    dir_walk(img, lba, size, take_cb, &t);
    return t.found;
}

int iso_find(iso_img *img, const char *path, iso_ent *out)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    char *p = tmp;
    while (*p == '/') p++;
    uint32_t lba = img->root_lba, size = img->root_size;
    for (;;) {
        char *slash = strchr(p, '/');
        if (slash) *slash = 0;
        if (!*p) return 0;
        iso_ent e;
        if (!dir_find(img, lba, size, p, &e)) return 0;
        if (!slash) { *out = e; return 1; }
        if (!e.dir) return 0;
        lba = e.lba;
        size = e.size;
        p = slash + 1;
    }
}

struct list_ctx { iso_list_fn fn; void *user; };

static int list_cb(void *ctx, const char *name, const iso_ent *ent, int is_dir)
{
    struct list_ctx *l = ctx;
    return l->fn(l->user, name, ent, is_dir);
}

int iso_list(iso_img *img, const char *dir, iso_list_fn fn, void *ctx)
{
    iso_ent e;
    if (!iso_find(img, dir, &e) || !e.dir) return 0;
    struct list_ctx l = { fn, ctx };
    return dir_walk(img, e.lba, e.size, list_cb, &l);
}

/* A whole run of user sectors, read with one fread and then compacted (a
   MODE1/2352 image carries a 304-byte header and tail a sector). */
#define RUN_SECTORS 64
static unsigned char g_run[RUN_SECTORS * 2352];

long iso_read(iso_img *img, const iso_ent *ent, uint32_t off, void *dst, size_t n)
{
    if (off >= ent->size) return 0;
    if ((uint64_t)off + n > ent->size) n = ent->size - off;
    size_t done = 0;
    unsigned char *out = dst;
    while (done < n) {
        uint32_t lba = ent->lba + (off + (uint32_t)done) / 2048;
        uint32_t within = (off + (uint32_t)done) % 2048;
        size_t left = n - done;
        if (within == 0 && left >= 2048) {
            size_t ns = left / 2048;
            if (ns > RUN_SECTORS) ns = RUN_SECTORS;
            if (img->sector == 2048 && img->dataoff == 0) {
                if (read_at(img, img->data_start + (unsigned long long)lba * 2048,
                            out + done, ns * 2048)) return done ? (long)done : -1;
            } else {
                size_t raw = ns * (size_t)img->sector;
                if (read_at(img, img->data_start + (unsigned long long)lba * (unsigned)img->sector,
                            g_run, raw)) return done ? (long)done : -1;
                for (size_t i = 0; i < ns; i++)
                    memcpy(out + done + i * 2048, g_run + i * (size_t)img->sector + (size_t)img->dataoff, 2048);
            }
            done += ns * 2048;
            continue;
        }
        size_t chunk = 2048 - within;
        if (chunk > left) chunk = left;
        if (user_sector(img, lba, g_run)) return done ? (long)done : -1;
        memcpy(out + done, g_run + within, chunk);
        done += chunk;
    }
    return (long)done;
}

/* ---- CUE -------------------------------------------------------------- */

typedef struct {
    int number;
    int audio;
    int mode_sector;                    /* 2352 or 2048 */
    int mode_off;
    unsigned index01;                   /* in sectors */
    int have_index;
} cue_track;

static int cue_msf(const char *s, unsigned *sectors)
{
    int m = 0, sec = 0, f = 0;
    if (sscanf(s, "%d:%d:%d", &m, &sec, &f) != 3) return 0;
    if (m < 0 || sec < 0 || sec > 59 || f < 0 || f > 74) return 0;
    *sectors = (unsigned)((m * 60 + sec) * 75 + f);
    return 1;
}

/* Parses the cue; returns the image file's path (relative to the cue folder)
   and the data track's geometry and the audio tracks. */
static int parse_cue(const char *cuepath, char *bin, size_t binn,
                     int *sector, int *dataoff, unsigned long long *data_start,
                     iso_track *tracks, int *ntracks, char *err, size_t errn)
{
    FILE *f = fopen(cuepath, "r");
    if (!f) { snprintf(err, errn, "cannot open the cue"); return 0; }
    char folder[ISO_PATH], line[512];
    dir_name(cuepath, folder, sizeof folder);
    cue_track tr[64];
    int ntr = 0, have_file = 0;
    char file[420] = "";
    int line_no = 0;
    while (fgets(line, sizeof line, f)) {
        line_no++;
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (!strncasecmp(s, "FILE", 4) && isspace((unsigned char)s[4])) {
            char *q = strchr(s, '"');
            if (q) {
                char *e = strchr(q + 1, '"');
                if (e) {
                    size_t n = (size_t)(e - q - 1);
                    if (n >= sizeof file) n = sizeof file - 1;
                    memcpy(file, q + 1, n);
                    file[n] = 0;
                    have_file = 1;
                }
            } else {
                char name[420];
                if (sscanf(s + 4, "%419s", name) == 1) {
                    snprintf(file, sizeof file, "%s", name);
                    have_file = 1;
                }
            }
        } else if (!strncasecmp(s, "TRACK", 5) && isspace((unsigned char)s[5])) {
            if (ntr < (int)(sizeof tr / sizeof tr[0])) {
                cue_track *t = &tr[ntr];
                memset(t, 0, sizeof *t);
                char mode[32] = "";
                if (sscanf(s + 5, "%d %31s", &t->number, mode) == 2) {
                    t->audio = !strcasecmp(mode, "AUDIO");
                    if (!strcasecmp(mode, "MODE1/2352")) { t->mode_sector = 2352; t->mode_off = 16; }
                    else if (!strcasecmp(mode, "MODE1/2048")) { t->mode_sector = 2048; t->mode_off = 0; }
                    else if (!strcasecmp(mode, "MODE2/2352")) { t->mode_sector = 2352; t->mode_off = 24; }
                    else if (!strcasecmp(mode, "MODE2/2048")) { t->mode_sector = 2048; t->mode_off = 0; }
                    else if (t->audio) { t->mode_sector = 2352; t->mode_off = 0; }
                    else t->mode_sector = 2352, t->mode_off = 16;
                    ntr++;
                }
            }
        } else if (!strncasecmp(s, "INDEX", 5) && isspace((unsigned char)s[5])) {
            int index = -1;
            char msf[32] = "";
            if (sscanf(s + 5, "%d %31s", &index, msf) == 2 && index == 1 && ntr) {
                unsigned sectors;
                if (cue_msf(msf, &sectors)) {
                    tr[ntr - 1].index01 = sectors;
                    tr[ntr - 1].have_index = 1;
                }
            }
        }
    }
    fclose(f);
    if (!have_file || !ntr) {
        snprintf(err, errn, "the cue has no file or tracks (line %d)", line_no);
        return 0;
    }
    if (cuepath) {
        /* the cue's folder + its file name; a path already there is kept */
        if (file[0] == '/') snprintf(bin, binn, "%s", file);
        else snprintf(bin, binn, "%s/%s", folder, file);
    }
    int data = -1;
    for (int i = 0; i < ntr; i++)
        if (!tr[i].audio) { data = i; break; }
    if (data < 0) {
        snprintf(err, errn, "the cue has no data track");
        return 0;
    }
    if (!tr[data].have_index) {
        snprintf(err, errn, "the data track has no INDEX 01");
        return 0;
    }
    *sector = tr[data].mode_sector;
    *dataoff = tr[data].mode_off;
    *data_start = (unsigned long long)tr[data].index01 * (unsigned)tr[data].mode_sector;

    /* the audio tracks' byte ranges; a track ends where the next begins */
    struct stat st;
    unsigned long long file_bytes = 0;
    if (!stat(bin, &st)) file_bytes = (unsigned long long)st.st_size;
    *ntracks = 0;
    for (int i = 0; i < ntr && *ntracks < 32; i++) {
        if (!tr[i].audio || !tr[i].have_index) continue;
        unsigned long long start = (unsigned long long)tr[i].index01 * 2352;
        unsigned long long end = file_bytes;
        for (int j = i + 1; j < ntr; j++)
            if (tr[j].have_index) { end = (unsigned long long)tr[j].index01 * 2352; break; }
        if (end <= start) continue;
        iso_track *t = &tracks[(*ntracks)++];
        t->number = tr[i].number;
        t->start = start;
        t->length = end - start;
    }
    return 1;
}

/* the .cue beside x.bin, if it is there */
static int sibling_cue(const char *bin, char *out, size_t outn)
{
    char base[ISO_PATH];
    snprintf(base, sizeof base, "%s", bin);
    char *dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(out, outn, "%s.cue", base);
    struct stat st;
    return !stat(out, &st);
}

/* ---- open ------------------------------------------------------------- */

iso_img *iso_open(const char *path, char *err, size_t errn)
{
    char real[ISO_PATH];
    int sector = 0, dataoff = 0, from_cue = 0;
    unsigned long long data_start = 0;
    iso_track cues[32];
    int ncue = 0;

    if (err) err[0] = 0;
    if (!path || !*path) { if (err) snprintf(err, errn, "no image"); return NULL; }

    if (has_ext(path, ".cue")) {
        char cueerr[128];
        if (!parse_cue(path, real, sizeof real, &sector, &dataoff, &data_start,
                       cues, &ncue, cueerr, sizeof cueerr)) {
            if (err) snprintf(err, errn, "%s", cueerr);
            return NULL;
        }
        from_cue = 1;
    } else {
        snprintf(real, sizeof real, "%s", path);
        char cue[ISO_PATH];
        if (has_ext(path, ".bin") && sibling_cue(path, cue, sizeof cue)) {
            char cueerr[128];
            if (parse_cue(cue, real, sizeof real, &sector, &dataoff, &data_start,
                          cues, &ncue, cueerr, sizeof cueerr)) from_cue = 1;
        }
    }

    iso_img *img = calloc(1, sizeof *img);
    if (!img) { if (err) snprintf(err, errn, "out of memory"); return NULL; }
    snprintf(img->path, sizeof img->path, "%s", real);
    base_name(real, img->name, sizeof img->name);
    img->f = fopen(real, "rb");
    if (!img->f) {
        if (err) snprintf(err, errn, "cannot open %s", img->name);
        free(img);
        return NULL;
    }
    img->from_cue = from_cue;

    if (!from_cue) {
        /* a plain .iso, or a .bin sniffed at both sector sizes */
        unsigned char sec[2048];
        int found = 0;
        if (has_ext(real, ".iso")) {
            sector = 2048; dataoff = 0; data_start = 0;
            found = 1;
        } else {
            struct { int size, off; } try[2] = { { 2352, 16 }, { 2048, 0 } };
            for (int i = 0; i < 2 && !found; i++) {
                sector = try[i].size;
                dataoff = try[i].off;
                if (read_at(img, (unsigned long long)16 * (unsigned)try[i].size + (unsigned)try[i].off,
                            sec, sizeof sec) == 0 &&
                    !memcmp(sec + 1, "CD001", 5)) found = 1;
            }
            if (found) {
                /* a MODE2/2352 image starts its user data 24 bytes in */
                if (sector == 2352 && sec[15] == 2) dataoff = 24;
            }
        }
        if (!found) {
            if (err) snprintf(err, errn, "%s is not an ISO or a MODE1/2352 image", img->name);
            fclose(img->f); free(img);
            return NULL;
        }
    }

    img->sector = sector;
    img->dataoff = dataoff;
    img->data_start = data_start;
    if (from_cue) {
        img->ntrack = ncue;
        memcpy(img->track, cues, sizeof(iso_track) * (size_t)ncue);
    }

    unsigned char pvd[2048];
    if (user_sector(img, 16, pvd) || memcmp(pvd + 1, "CD001", 5) || pvd[0] != 1) {
        if (err) snprintf(err, errn, "%s has no ISO9660 filesystem", img->name);
        fclose(img->f); free(img);
        return NULL;
    }
    img->root_lba = (uint32_t)pvd[158] | (uint32_t)pvd[159] << 8 |
                    (uint32_t)pvd[160] << 16 | (uint32_t)pvd[161] << 24;
    img->root_size = (uint32_t)pvd[166] | (uint32_t)pvd[167] << 8 |
                     (uint32_t)pvd[168] << 16 | (uint32_t)pvd[169] << 24;
    img->data_bytes = ((unsigned long long)((uint32_t)pvd[80] | (uint32_t)pvd[81] << 8 |
                      (uint32_t)pvd[82] << 16 | (uint32_t)pvd[83] << 24)) * 2048;
    if (!img->root_lba || !img->root_size) {
        if (err) snprintf(err, errn, "%s has an empty root folder", img->name);
        fclose(img->f); free(img);
        return NULL;
    }
    return img;
}

void iso_close(iso_img *img)
{
    if (!img) return;
    if (img->f) fclose(img->f);
    free(img);
}

const char *iso_name(const iso_img *img) { return img ? img->name : ""; }
int iso_is_cue(const iso_img *img) { return img ? img->from_cue : 0; }

int iso_audio_tracks(const iso_img *img) { return img ? img->ntrack : 0; }

const iso_track *iso_audio_track(const iso_img *img, int i)
{
    if (!img || i < 0 || i >= img->ntrack) return NULL;
    return &img->track[i];
}

long iso_read_audio(iso_img *img, int i, unsigned long long off, void *dst, size_t n)
{
    const iso_track *t = iso_audio_track(img, i);
    if (!t || off >= t->length) return 0;
    if (off + n > t->length) n = (size_t)(t->length - off);
    if (fseeko(img->f, (off_t)(t->start + off), SEEK_SET)) return -1;
    return (long)fread(dst, 1, n, img->f);
}
