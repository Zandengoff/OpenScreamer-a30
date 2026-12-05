#!/bin/sh
# Build the Miyoo A30 binary in the shared a30-toolchain image.
#
#   ./port/a30/build.sh            -> port/a30/out/openscreamer
#   A30_IMAGE=... ./port/a30/build.sh
#
# a30-toolchain:latest provides arm-linux-gnueabihf-gcc 13.3, CMake 3.31, the
# A30 root filesystem at /workspace/miyooa30 and SDL2 2.26.1 headers.
set -eu

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
BUILD="$ROOT/port/build-a30"
OUT="$HERE/out"

# The compiler changed from GCC 8.3 (/usr/bin/...) to the canonical GCC 13.3
# (/opt/gcc13-a30/bin/...).  A stale CMakeCache would pin the old compiler
# path, so always start this build tree from scratch.
rm -rf "$BUILD"
mkdir -p "$OUT"

A30_BUILD_DIR="$BUILD" \
A30_CMAKE_SOURCE=/src/port \
A30_TOOLCHAIN=/src/port/a30/toolchain-a30.cmake \
A30_CMAKE_ARGS='-DOS_A30=ON' \
A30_GENERATOR='Unix Makefiles' \
A30_MIYOO_FLAG=0 \
A30_AS_USER=1 \
    sh "${A30BUILD:-/home/zan/a30build}/run-cmake-build.sh"

cp "$BUILD/openscreamer" "$OUT/openscreamer"
cp "$BUILD/openscreamer-setup" "$OUT/openscreamer-setup"
cp "$BUILD/a30probe" "$OUT/a30probe"

echo "[a30] built $OUT/openscreamer"
file "$OUT/openscreamer"
arm-linux-gnueabihf-readelf -h "$OUT/openscreamer" 2>/dev/null | \
    grep -E 'Class|Machine|Flags' || true
