#!/bin/sh
# Drive the A30's own launcher around OpenScreamer.
#
#   ./port/a30/harness.sh status
#   ./port/a30/harness.sh start [CMD]     (default: the OpenScreamer entry)
#   ./port/a30/harness.sh stop
#   ./port/a30/harness.sh log [N]
#   ./port/a30/harness.sh shot [FILE]     (capture /dev/fb0 and fetch it)
#
# It uses the helper ssh scripts from ~/a30build, the same as the PaperBoat
# and JGR deployments.  Override with A30_SSHX / A30_SCPX.
set -u

HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
SSHX=${A30_SSHX:-/home/zan/a30build/sshx}
SCPX=${A30_SCPX:-/home/zan/a30build/scp_x}
HOST=${A30_HOST:-spruce@192.168.0.119}
ROOT=${A30_DEST:-/mnt/SDCARD/Roms/A30PORTS}
GAME="$ROOT/OpenScreamer"
CMD=${A30_GAME_CMD:-sh "'$ROOT/OpenScreamer.sh'"}
PROC=openscreamer

run() { python3 "$SSHX" "$1"; }
runq() {
    python3 "$SSHX" "$1" 2>/dev/null | tr -d '\r' | tr '\n\t' '  ' | sed -e 's/[[:space:]]\{1,\}/ /g' -e 's/^ //' -e 's/ $//'
}
pidof_menu() { runq "pidof MainUI 2>/dev/null"; }
pidof_game() { runq "pidof $PROC 2>/dev/null"; }
pidof_princ() { runq "pidof principal.sh 2>/dev/null"; }
menu_up() { [ -n "$(pidof_menu)" ]; }
game_up() { [ -n "$(pidof_game)" ]; }
now() { date +%s; }

wait_for() {
    deadline=$(( $(now) + $1 ))
    while [ "$(now)" -lt "$deadline" ]; do
        "$2" && { echo "    -> condition met"; return 0; }
        sleep 2
    done
    echo "    (timeout: $3)" >&2
    return 1
}

status() {
    echo "== A30 OpenScreamer state =="
    echo "menu (MainUI)       : [ $(pidof_menu) ]"
    echo "game ($PROC)      : [ $(pidof_game) ]"
    echo "principal.sh        : [ $(pidof_princ) ]"
    echo "staged cmd          : [ $(runq "cat /tmp/cmd_to_run.sh 2>/dev/null || echo absent") ]"
    echo "install             : [ $(runq "test -x '$GAME/openscreamer' && echo yes || echo no") ]"
}

start() {
    cmd="${1:-$CMD}"
    echo "[start] staging: $cmd"
    esc=$(printf '%s' "$cmd" | sed 's/"/\\"/g')
    runq "printf '%s' \"$esc\" > /tmp/cmd_to_run.sh && echo >> /tmp/cmd_to_run.sh && chmod a+x /tmp/cmd_to_run.sh"
    echo "[start] staged: [ $(runq "cat /tmp/cmd_to_run.sh 2>/dev/null") ]"
    m=$(pidof_menu)
    [ -n "$m" ] && runq "kill $m" && echo "[start] menu closed ($m)"
    wait_for 70 game_up "$PROC to start"
    status
}

stop() {
    g=$(pidof_game)
    [ -n "$g" ] && runq "kill $g" && echo "[stop] killed $PROC ($g)"
    wait_for 45 menu_up "the menu to reopen"
    status
}

log() { echo "[log] $GAME/log.txt"; runq "tail -n ${1:-40} '$GAME/log.txt' 2>/dev/null"; }

shot() {
    out=${1:-a30-screen.raw}
    runq "dd if=/dev/fb0 of=/tmp/a30fb.raw bs=1228800 count=1 2>/dev/null; ls -l /tmp/a30fb.raw"
    python3 "$SCPX" "spruce@192.168.0.119:/tmp/a30fb.raw" "$(dirname "$out")" || return 1
    mv "$(dirname "$out")/a30fb.raw" "$out" 2>/dev/null || true
    echo "[shot] $out"
}

case "${1:-status}" in
    status) status ;;
    start)  start "${2:-}" ;;
    stop)   stop ;;
    log)    log "${2:-40}" ;;
    shot)   shot "${2:-a30-screen.raw}" ;;
    *) echo "usage: $0 {status|start [CMD]|stop|log [N]|shot [FILE]}"; exit 2 ;;
esac
