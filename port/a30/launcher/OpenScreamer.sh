#!/bin/sh
# OpenScreamer - Miyoo A30 (spruceOS), A30PORTS layout.
#
# Extract the package into /mnt/SDCARD/Roms/A30PORTS/ so that this script and
# the "OpenScreamer" folder sit together.  It appears in Games -> Ports as
# "OpenScreamer"; the first page asks which game to play (the last choice is
# lit).  Both games' folders are already inside "OpenScreamer":
#
#   OpenScreamer/screamer/    your Screamer folder (DATA, GFX, CONFIG)
#   OpenScreamer/screamer2/   your Screamer 2 folder (DATA, GFX, ANIMS, CONFIG)
#
# The picture is 4:3: 320x200, or 640x400 chosen in each game's settings.
# HOME quits to the A30 menu (SELECT + START held two seconds also does).
#
# If the picture comes out upside down, uncomment the next line (or use 0 for
# a landscape window when developing on a desktop):
# export OS_A30_ROTATE=90
#
# If the shoulder buttons are the wrong way round (R1 changes gear down),
# uncomment this to exchange them:
# export OS_A30_SHOULDERS=swap
#
# The steering stick's deadzone, in raw SDL units (default 4915, about
# 15% of the range; 0 = none):
# export OS_A30_STICK_DEADZONE=4915

GAME_DIR="$(CDPATH= cd -- "$(dirname "$0")" && pwd)/OpenScreamer"
cd "$GAME_DIR" || exit 1

export HOME="$GAME_DIR"
export OPENSCREAMER_HOME="$GAME_DIR"
export LD_LIBRARY_PATH="/usr/miyoo/lib:/usr/miyoo/lib/sdl2:/usr/lib:$GAME_DIR/lib:$LD_LIBRARY_PATH"
export SDL_VIDEODRIVER=mali
export SDL_AUDIODRIVER=alsa

# The A30's stick daemon: d-pad mode while the game runs (as the other ports).
killall -q -USR2 joystickinput 2>/dev/null

# Keep the last two runs' logs next to the current one.
[ -f log.1.txt ] && mv -f log.1.txt log.2.txt
[ -f log.txt ] && mv -f log.txt log.1.txt

./openscreamer "$@" > log.txt 2>&1
ret=$?

killall -q -USR1 joystickinput 2>/dev/null
exit $ret
