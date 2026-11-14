#!/bin/sh
# Build the Miyoo A30 binary in the proven A30 cross-build image.
#
#   ./port/a30/build.sh            -> port/a30/out/openscreamer
#   A30_IMAGE=... ./port/a30/build.sh
#
# The image (paperboat-a30:build) has arm-linux-gnueabihf-gcc, CMake 3.31,
# the A30 root filesystem at /workspace/miyooa30 and SDL2 2.26.1 headers.
set -eu

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
IMAGE=${A30_IMAGE:-paperboat-a30:build}
BUILD=/src/port/build-a30
OUT="$HERE/out"

mkdir -p "$OUT"

docker run --rm --user "$(id -u):$(id -g)" \
    -v "$ROOT:/src" -w /src \
    "$IMAGE" \
    bash -lc "cmake -S port -B '$BUILD' \
        -DCMAKE_TOOLCHAIN_FILE=/src/port/a30/toolchain-a30.cmake \
        -DOS_A30=ON -DCMAKE_BUILD_TYPE=Release && \
      cmake --build '$BUILD' -j\$(nproc) && \
      cp '$BUILD/openscreamer' port/a30/out/openscreamer && \
      cp '$BUILD/a30probe' port/a30/out/a30probe"

echo "[a30] built $OUT/openscreamer"
file "$OUT/openscreamer"
arm-linux-gnueabihf-readelf -h "$OUT/openscreamer" 2>/dev/null | \
    grep -E 'Class|Machine|Flags' || true
