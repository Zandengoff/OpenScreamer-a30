#!/bin/sh
# Copy the staged A30 package to the device.  Nothing is uploaded without
# --yes: the default prints what would happen and stops.
#
#   ./port/a30/deploy.sh                 show the plan, upload nothing
#   ./port/a30/deploy.sh --yes           upload it
#
# Then launch it from the device's Games -> Ports ("OpenScreamer") or through
# the spruce menu supervisor:
#
#   A30_GAME_CMD="sh '/mnt/SDCARD/Roms/A30PORTS/OpenScreamer.sh'" \
#       /home/zan/a30build/harness.sh start
#
# The device address and destination can be changed:
#   A30_HOST=spruce@192.168.0.119  A30_DEST=/mnt/SDCARD/Roms/A30PORTS
set -eu

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
DIST="$HERE/dist"
TAR="$HERE/dist/openscreamer-a30.tar"
HOST=${A30_HOST:-spruce@192.168.0.119}
DEST=${A30_DEST:-/mnt/SDCARD/Roms/A30PORTS}

[ -d "$DIST/OpenScreamer" ] || { echo "[deploy] run ./port/a30/stage.sh first" >&2; exit 1; }

if [ "${1:-}" != "--yes" ]; then
    echo "[deploy] NOT UPLOADING.  This would do:"
    echo "  tar -C '$DIST' -cf '$TAR' OpenScreamer.sh OpenScreamer"
    echo "  scp '$TAR' '$HOST:/mnt/SDCARD/'"
    echo "  ssh '$HOST' 'tar -xf /mnt/SDCARD/openscreamer-a30.tar -C $DEST && rm -f /mnt/SDCARD/openscreamer-a30.tar'"
    echo "  (then launch from the device's Games -> Ports menu)"
    echo
    du -sh "$DIST"
    echo "[deploy] rerun with --yes when you have confirmed the destination."
    exit 0
fi

echo "[deploy] packing"
tar -C "$DIST" -cf "$TAR" OpenScreamer.sh OpenScreamer
sha256sum "$TAR" > "$TAR.sha256"
du -h "$TAR"

echo "[deploy] checking $HOST"
ssh -o ConnectTimeout=15 -o StrictHostKeyChecking=no "$HOST" \
    "test -d '$DEST' && echo DEST_OK && df -h /mnt/SDCARD | tail -1" | grep -q DEST_OK || {
    echo "[deploy] $HOST is not reachable or $DEST is not there" >&2
    exit 2
}

echo "[deploy] uploading $(du -h "$TAR" | cut -f1) - this takes a few minutes"
scp -o StrictHostKeyChecking=no "$TAR" "$HOST:/mnt/SDCARD/openscreamer-a30.tar"

echo "[deploy] extracting"
ssh -o StrictHostKeyChecking=no "$HOST" \
    "tar -xf /mnt/SDCARD/openscreamer-a30.tar -C '$DEST' && rm -f /mnt/SDCARD/openscreamer-a30.tar && chmod +x '$DEST/OpenScreamer.sh' '$DEST/OpenScreamer/openscreamer'"
ssh -o StrictHostKeyChecking=no "$HOST" \
    "test -f '$DEST/OpenScreamer/openscreamer' && test -f '$DEST/OpenScreamer/screamer2/DATA/MAP1.DAT' && echo INSTALL_OK"

echo "[deploy] installed.  Launch it from Games -> Ports -> OpenScreamer."
