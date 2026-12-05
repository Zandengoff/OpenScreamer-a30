/*
 * container.h - a file out of one of the game's .DAT containers.
 *
 * The extractor needs a few pictures from inside the disc's containers to
 * draw its own menu: the format is the game's (data, then a directory of
 * 32-byte records, then the directory's size; names XOR 0x3A; methods 0 and
 * the game's LZW).
 */
#ifndef OS_SETUP_CONTAINER_H
#define OS_SETUP_CONTAINER_H

#include <stddef.h>

/* Returns a newly allocated copy of `name` out of the container `dat`, or
   NULL.  The caller frees it. */
unsigned char *dat_get(const unsigned char *dat, size_t len, const char *name,
                       size_t *out_len);

#endif
