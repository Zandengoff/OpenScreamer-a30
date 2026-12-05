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

# First run (or a newly added disc image): copy the game's data out of the
# user's own disc images, and make Screamer 2's music.  The tool returns at
# once when there is nothing to do.
if [ -x ./openscreamer-setup ] && [ -z "${OS_SETUP_SKIP:-}" ]; then
    ./openscreamer-setup >> log.txt 2>&1
fi

./openscreamer "$@" >> log.txt 2>&1
ret=$?

killall -q -USR1 joystickinput 2>/dev/null
exit $ret
