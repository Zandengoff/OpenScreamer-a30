#!/bin/sh
# Copy the staged A30 package to the test device (192.168.0.119), using the
# same helper scripts as the PaperBoat/JGR deployments.
#
#   ./port/a30/deploy.sh                 print the plan; upload nothing
#   ./port/a30/deploy.sh --yes           upload and install
#   ./port/a30/deploy.sh --yes --launch  ... and start it through the A30 menu
#
# The package is port/a30/dist (make it with ./port/a30/stage.sh):
#   OpenScreamer.sh
#   OpenScreamer/{openscreamer,README.md,screamer/,screamer2/}
#
# Environment:
#   A30_HOST=spruce@192.168.0.119   A30_DEST=/mnt/SDCARD/Roms/A30PORTS
#   A30_SSHX=... A30_SCPX=... A30_SSHLONG=...
set -eu

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
DIST="$HERE/dist"
TAR="$HERE/dist/openscreamer-a30.tar"
HOST=${A30_HOST:-spruce@192.168.0.119}
DEST=${A30_DEST:-/mnt/SDCARD/Roms/A30PORTS}
NAME=OpenScreamer
SSHX=${A30_SSHX:-/home/zan/a30build/sshx}
SCPX=${A30_SCPX:-/home/zan/a30build/scp_x}
SSHLONG=${A30_SSHLONG:-/home/zan/psp_jgr_portable/a30/tools/ssh_long.py}

LAUNCH=0
YES=0
for a in "$@"; do
    case "$a" in
        --yes) YES=1 ;;
        --launch) LAUNCH=1 ;;
        *) echo "usage: $0 [--yes] [--launch]" >&2; exit 2 ;;
    esac
done

[ -d "$DIST/OpenScreamer" ] || { echo "[deploy] run ./port/a30/stage.sh first" >&2; exit 1; }
[ -x "$SSHX" ] || { echo "[deploy] missing $SSHX" >&2; exit 1; }
[ -x "$SCPX" ] || { echo "[deploy] missing $SCPX" >&2; exit 1; }
[ -f "$SSHLONG" ] || SSHLONG=

run() { python3 "$SSHX" "$1"; }
runq() { python3 "$SSHX" "$1" 2>/dev/null | tr -d '\r' | tr '\n\t' '  ' | sed -e 's/[[:space:]]\{1,\}/ /g' -e 's/^ //' -e 's/ $//'; }

if [ "$YES" -ne 1 ]; then
    echo "[deploy] NOT UPLOADING.  This would do:"
    echo "  tar -C '$DIST' -cf '$TAR' $NAME.sh $NAME"
    echo "  scp '$TAR' '$HOST:/mnt/SDCARD/openscreamer-a30.tar'"
    echo "  ssh '$HOST' 'tar -xf /mnt/SDCARD/openscreamer-a30.tar -C $DEST ...'"
    echo "  verify $NAME/openscreamer and both games' data; optionally launch"
    echo
    du -sh "$DIST"
    echo "[deploy] rerun with --yes (add --launch to start it) when ready."
    exit 0
fi

echo "[deploy] checking $HOST"
runq "echo A30_OK; df -h /mnt/SDCARD 2>/dev/null | tail -1" | grep -q A30_OK || {
    echo "[deploy] device is not reachable" >&2
    exit 2
}
echo "[deploy] free space: $(runq "df -h /mnt/SDCARD | tail -1")"

echo "[deploy] packing"
tar -C "$DIST" -cf "$TAR" "$NAME.sh" "$NAME"
sha256sum "$TAR" > "$TAR.sha256"
du -h "$TAR"

echo "[deploy] uploading $(du -h "$TAR" | cut -f1) (this takes a few minutes)"
python3 "$SCPX" "$TAR" "$HOST:/mnt/SDCARD/openscreamer-a30.tar"

echo "[deploy] extracting on the device"
EXTRACT="mkdir -p '$DEST' && tar -xf /mnt/SDCARD/openscreamer-a30.tar -C '$DEST' && rm -f /mnt/SDCARD/openscreamer-a30.tar && chmod +x '$DEST/$NAME.sh' '$DEST/$NAME/openscreamer' && echo INSTALL_DONE"
if [ -n "$SSHLONG" ]; then
    python3 "$SSHLONG" "$EXTRACT" 1800 | tail -5
else
    run "$EXTRACT"
fi

echo "[deploy] verifying"
runq "test -x '$DEST/$NAME/openscreamer' && \
      test -f '$DEST/$NAME/screamer/DATA/GEN.DAT' && \
      test -f '$DEST/$NAME/screamer/GFX/MAP1H.DAT' && \
      test -f '$DEST/$NAME/screamer2/DATA/GEN.DAT' && \
      test -f '$DEST/$NAME/screamer2/GFX/MAP1H01.DAT' && \
      test -f '$DEST/$NAME/screamer2/ANIMS/SCENE011.DAT' && \
      test -f '$DEST/$NAME/screamer2/music/track_02.ogg' && echo INSTALL_OK" | grep -q INSTALL_OK || {
    echo "[deploy] the installed files are incomplete" >&2
    exit 1
}
runq "ls -lh '$DEST/$NAME.sh' '$DEST/$NAME/openscreamer'; du -sh '$DEST/$NAME/screamer' '$DEST/$NAME/screamer2'"

echo "[deploy] installed at $DEST/$NAME (entry: $DEST/$NAME.sh)"

if [ "$LAUNCH" -eq 1 ]; then
    echo "[deploy] launching through the A30 menu supervisor"
    "$HERE/harness.sh" start
    sleep 8
    "$HERE/harness.sh" status
    "$HERE/harness.sh" log 60
    "$HERE/harness.sh" shot "$HERE/a30-screen.raw"
fi
