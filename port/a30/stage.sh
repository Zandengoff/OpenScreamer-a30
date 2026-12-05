#!/bin/sh
# Stage the A30 package: the binary, the launcher, the two games' data and the
# music, in the A30PORTS layout.  This does NOT copy anything to the device.
#
#   ./port/a30/stage.sh                 build if needed, copy the game data,
#                                       make OGG music from the CUE/BIN if it
#                                       is not there yet
#   A30_SKIP_BUILD=1 ./port/a30/stage.sh
#   A30_SKIP_MUSIC=1 ./port/a30/stage.sh
#
# The result is port/a30/dist/:
#   OpenScreamer.sh
#   OpenScreamer/openscreamer
#   OpenScreamer/screamer/{DATA,GFX,CONFIG}
#   OpenScreamer/screamer2/{DATA,GFX,ANIMS,CONFIG,music}
#   OpenScreamer/README.md
set -eu

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
DIST="$HERE/dist"
OUT="$HERE/out"
NAME=OpenScreamer
SRC1="$ROOT/game_data/Screamer"
SRC2="$ROOT/game_data/Screamer 2"

[ -d "$SRC1" ] || { echo "[stage] missing $SRC1" >&2; exit 1; }
[ -d "$SRC2" ] || { echo "[stage] missing $SRC2" >&2; exit 1; }

if [ -z "${A30_SKIP_BUILD:-}" ] || [ ! -x "$OUT/openscreamer" ]; then
    "$HERE/build.sh"
fi

rm -rf "$DIST"
mkdir -p "$DIST/$NAME/screamer" "$DIST/$NAME/screamer2"
cp -p "$OUT/openscreamer" "$DIST/$NAME/openscreamer"
cp -p "$OUT/openscreamer-setup" "$DIST/$NAME/openscreamer-setup"
cp -p "$HERE/launcher/OpenScreamer.sh" "$DIST/OpenScreamer.sh"
chmod +x "$DIST/OpenScreamer.sh" "$DIST/$NAME/openscreamer" "$DIST/$NAME/openscreamer-setup"
cp -p "$HERE/README.md" "$DIST/$NAME/README.md"

echo "[stage] copying the games (the CUE/BIN and GOG extras are not needed)"
for d in DATA GFX CONFIG; do
    [ -d "$SRC1/$d" ] && cp -a "$SRC1/$d" "$DIST/$NAME/screamer/"
done
for d in DATA GFX ANIMS CONFIG; do
    [ -d "$SRC2/$d" ] && cp -a "$SRC2/$d" "$DIST/$NAME/screamer2/"
done

if [ -z "${A30_SKIP_MUSIC:-}" ]; then
    mkdir -p "$DIST/$NAME/screamer2/music"
    if ls "$SRC2"/music/track_*.ogg >/dev/null 2>&1; then
        echo "[stage] copying the music already made in $SRC2/music"
        cp -p "$SRC2"/music/track_*.ogg "$DIST/$NAME/screamer2/music/"
    elif ls "$SRC2"/music/track_*.wav >/dev/null 2>&1; then
        echo "[stage] copying the WAV music in $SRC2/music"
        cp -p "$SRC2"/music/track_*.wav "$DIST/$NAME/screamer2/music/"
    else
        echo "[stage] making Screamer 2's music from its CUE/BIN"
        if command -v ffmpeg >/dev/null 2>&1; then
            python3 "$ROOT/tools/s2_music.py" --game "$SRC2" \
                --out "$DIST/$NAME/screamer2/music" --format ogg
        elif command -v docker >/dev/null 2>&1; then
            python3 "$ROOT/tools/s2_music.py" --game "$SRC2" \
                --out "$DIST/$NAME/screamer2/music" --format ogg \
                --ffmpeg-docker "${A30_FFMPEG_IMAGE:-jrottenberg/ffmpeg:4.4-alpine}" \
                || python3 "$ROOT/tools/s2_music.py" --game "$SRC2" \
                    --out "$DIST/$NAME/screamer2/music" --format wav
        else
            echo "[stage] no ffmpeg; keeping WAV (the port reads it too)"
            python3 "$ROOT/tools/s2_music.py" --game "$SRC2" \
                --out "$DIST/$NAME/screamer2/music" --format wav
        fi
    fi
fi

echo "[stage] done: $DIST"
du -sh "$DIST"
find "$DIST" -maxdepth 2 -name '*.sh' -o -maxdepth 2 -name openscreamer | sort
