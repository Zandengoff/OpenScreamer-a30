/*
 * iso.h - the game discs, read by the A30's first-run extraction tool.
 *
 * The originals were sold on CD: Screamer's image is an ISO (2048 bytes a
 * sector) or a BIN/CUE; Screamer 2's GOG image is one BIN with a MODE1/2352
 * data track followed by its CD audio.  This reads only what the extractor
 * needs: the ISO9660 tree, files by path, and the audio tracks' byte ranges
 * in the BIN.  Nothing is copied into memory whole.
 */
#ifndef OS_SETUP_ISO_H
#define OS_SETUP_ISO_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t lba;                       /* in 2048-byte user sectors */
    uint32_t size;
    uint8_t  dir;                       /* 1 for a directory */
} iso_ent;

typedef struct {
    int number;                         /* the CD track number (2..99) */
    unsigned long long start;           /* byte offset in the image file */
    unsigned long long length;          /* audio bytes (2352 a sector) */
} iso_track;

typedef struct iso_img iso_img;

/* One entry of a directory; `name` is the ISO name without ";1". */
typedef int (*iso_list_fn)(void *ctx, const char *name, const iso_ent *ent, int is_dir);

/* Opens an .iso, a .bin (its .cue is used when one sits beside it, for the
   audio tracks), or a .cue.  Returns NULL and fills `err` when it is not a
   readable game disc image. */
iso_img *iso_open(const char *path, char *err, size_t errn);
void     iso_close(iso_img *img);

const char *iso_name(const iso_img *img);          /* the file's base name */
int         iso_is_cue(const iso_img *img);

/* Paths are "DATA/GEN.DAT", any letter case.  Directories too. */
int iso_find(iso_img *img, const char *path, iso_ent *out);
int iso_list(iso_img *img, const char *dir, iso_list_fn fn, void *ctx);

/* Reads part of a file; returns the bytes read (0 at the end, -1 on error). */
long iso_read(iso_img *img, const iso_ent *ent, uint32_t off, void *dst, size_t n);

/* The CD audio tracks (Screamer 2's music); 0 when the image has none. */
int              iso_audio_tracks(const iso_img *img);
const iso_track *iso_audio_track(const iso_img *img, int i);
long             iso_read_audio(iso_img *img, int i, unsigned long long off,
                                void *dst, size_t n);

#endif
