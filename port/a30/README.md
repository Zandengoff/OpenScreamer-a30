# OpenScreamer on the Miyoo A30

The A30 is an ARMv7 (Allwinner A33, 4× Cortex-A7), 512 MB RAM, 480×640
portrait panel at 60 Hz, running spruceOS with SDL2 2.26.1 (`mali` video
driver, `opengles2` renderer) and glibc 2.23.

OpenScreamer is a software rasteriser writing an 8-bit palette picture.  On
the A30 the picture is scaled to 4:3 and turned a quarter turn by
`port/src/a30.c`; the game itself, its menus and both games' data are
unchanged.

## Build

The cross-build image is the one the other A30 ports use:

```sh
docker images | grep a30-toolchain        # a30-toolchain:latest
./port/a30/build.sh                       # -> port/a30/out/openscreamer
```

It configures `port/` with `-DOS_A30=ON`, the A30 SDL2 headers and the A30
root filesystem, and builds an ARM hard-float executable (max glibc symbol
2.7, well below the device's 2.23).  A plain `cmake -S port -B port/build`
still builds the desktop program; the A30 code is behind `OS_A30`.

`port/a30/probe.c` is a tiny picture test (no game data): it writes
`probe_src.ppm` and `probe_out.ppm` through the same present code.  It can be
built for the host with SDL2 or on the device with the A30 toolchain.

## Package

For a release zip (launcher, two binaries and `BUILD.txt`, with no game data):

```sh
./port/a30/package.py       # -> OpenScreamer-A30.zip
```

For the test-device package including game data, stage it with:

```sh
./port/a30/stage.sh
```

This makes `port/a30/dist/`:

```
OpenScreamer.sh                 the launcher / menu entry
OpenScreamer/
  openscreamer                  the ARM binary
  openscreamer-setup            first-run extraction from the discs
  README.md
  screamer/    DATA GFX CONFIG                    the user's Screamer
  screamer2/   DATA GFX ANIMS CONFIG music        the user's Screamer 2
```

The GOG extras (`SCREAM2.bin`, `SCREAM2.cue`, DOSBox files, the .EXE files)
are **not** copied: the port reads `DATA`/`GFX`/`ANIMS` directly.  The music
comes from `game_data/Screamer 2/music` if it is already there, otherwise
`tools/s2_music.py` makes it from the BIN/CUE.  Nothing here is uploaded to
the device.  On the device the same data can also be made by the first-run
tool from the user's own disc images (below), so the package may be shipped
without any of the games' folders at all.

## Install

Copy `OpenScreamer.sh` and the `OpenScreamer/` folder together into
`/mnt/SDCARD/Roms/A30PORTS/`, then launch **Games → Ports → OpenScreamer**.
The first page asks which game to play; it remembers the last answer.  Both
games' data is checked at start; a missing or damaged file is named on the
panel (and in `log.txt`).

The picture the Ports list shows for OpenScreamer is the game's own SCREAMER
logo: the first run lifts sprite 15 out of `GRAF/MENUL.SPR`, keeps the
sprite's transparent background, and writes it beside the launcher as
`../Imgs/OpenScreamer.png` and `.qoi`, where spruceOS looks for it.  It is
not in the package, and no artwork of the game's is copied out by hand
(`OS_A30_ICON_FORCE=1` makes it again on the next run).

`./port/a30/deploy.sh` prints the upload plan and does nothing; it requires
`--yes` to copy anything to the device.  Do not run it until the destination
and the build have been confirmed.

## First run: extraction from the discs

`openscreamer-setup` runs from `OpenScreamer.sh` before the game.  It looks
for a disc image in the install folder, or one level up in `A30PORTS/`:

- Screamer: `*.iso`, or a `*.bin` beside its `*.cue`;
- Screamer 2: `SCREAM2.bin` + `SCREAM2.cue` (the CD's audio is tracks 2..9).

Either game, or both, may be present.  The menu lists what it found and what
each choice will copy; `DATA`, `GFX` (and `ANIMS`, `CONFIG` for Screamer 2)
go to `screamer/` or `screamer2/`, and Screamer 2's CD audio becomes
`screamer2/music/track_NN.wav` (44.1 kHz stereo, the port reads WAV as well
as OGG/MP3).  Files already there at the same size are left alone; CONFIG
files that exist (the player's controls) are never overwritten.

Nothing is shipped with it: the menu's backdrop and the SCREAMER wordmark are
decoded from the disc's own `GRAF.DAT` (Screamer) or `GRAF1.DAT` (Screamer
2) as it starts, and every file it writes comes from the user's own image.

The tool exits at once when there is nothing to do, so it costs nothing on
later launches.  `OS_SETUP_FORCE=1` shows the menu anyway, `OS_SETUP_SKIP=1`
in the launcher skips it, `OS_SETUP_IMAGE=<path>` reads one chosen image,
and `OS_SETUP_SHOT=<file.ppm>` writes the menu as a picture (desktop checks).

## Controls

The A30 reports an `Xbox 360 Controller` (11 buttons, 6 axes, one hat):

| A30 | Race | Menus |
|---|---|---|
| bottom face button (labelled B) | accelerate | ENTER / choose |
| right face button (labelled A) | brake | ESC / back |
| d-pad | steer | move |
| L1 / R1 | gear down / up | |
| left face button (labelled Y) | next view (C) | |
| top face button (labelled X) | radar zoom / mirror (M) | |
| START | pause / ENTER | ENTER |
| SELECT | ESC / pause screen | ESC |
| HOME | quit to the A30 menu | quit to the A30 menu |
| SELECT + START, held 2 s | quit (backup) | quit (backup) |

The two face buttons are swapped from their labels, as asked: the **bottom**
button accelerates / confirms and the **right** button brakes / goes back.
R2 and L2 are unmapped.  An automatic car changes gear by itself: **L1/R1 do
nothing** in it (they work only in a manual car), and a pressed gear control
is kept out of the game's records when the car is automatic.  The A30's
shoulders are wired the other way round from SDL's names (R1 is
`leftshoulder`, L1 is `rightshoulder`); the port swaps them so **R1 is gear
up and L1 is gear down**.  The steering stick uses a deadzone of its own
(about 15% of the raw range; `OS_A30_STICK_DEADZONE=n` changes it, 0 removes
it).  A crash writes its signal, address and a backtrace to `log.txt`.

**ENTER YOUR NAME** works the same in both games (Screamer 1's name page and
its championship, and Screamer 2's title page): LEFT / RIGHT turn the
alphabet, **A** takes the letter and moves to the next one, **B** goes back to
the letter before, and the third letter taken goes on.  UP and DOWN do nothing
there.  A name already kept (anything but the default — `GRA` in Screamer 1,
`MIL` in Screamer 2) starts with the selection on its **last** letter, so
**A alone** goes straight on; **B** is the first press that changes anything.

**The A30 has no keyboard, and the port ignores every keyboard key on it.**
The device's `joystickinput` daemon turns the pad into keyboard keys; those
arrived as a second copy of every press (one ENTER on the track screen ran
straight through the car screen into the race, and the d-pad moved two
lines).  Menus and driving now read the pad only.  Screamer 2's `P` CD player
is its pause screen; `M`/`R` toggles the mirror.

## Picture

Both games are shown 4:3, as their DOS versions were: 320×200 is scaled to
640×480, 640×400 fills the panel with a slight vertical stretch.  Choose
`RESOLUTION` in Screamer's OPTIONS or Screamer 2's GAME SETTINGS (or `-res
high` for one run).  Both sizes are supported; high resolution is the target,
and its frame rate must be confirmed on the device.

The present is the GPU path by default (SDL's `opengles2` renderer, one
scaled and rotated draw).  If the renderer is software, or
`OS_A30_PRESENT=cpu` is set, the CPU path does the same through a 480×640
buffer.  `OS_A30_ROTATE=90` turns the picture the other way; the launcher has
a commented line for it.  `OS_A30_WINDOWED=1` is for a desktop test (a plain
480×640 window instead of fullscreen).

There is no FPS counter on the picture (it drew broken and was taken out);
`port/a30/perf.py` reads the running profiler instead (below).
`OS_INPUTLOG=1` writes the controller's mapping, every control's changes and
(in a race) the gearbox's state and each gear input to `log.txt`.

The running profiler is in memory, not in `log.txt`: `a30.c` keeps frames,
FPS, frame/work/present times (last, mean, max), size, game and rotation in a
96-byte struct in `/dev/shm` (tmpfs).  Read it while the game runs with:

```sh
./port/a30/perf.py              # one reading
./port/a30/perf.py --watch 1 --for 20
```

It uses `~/a30build/scp_x` (or `A30_SCPX`).  `OS_FRAMELOG=1` remains a
developer switch, but the A30 measurements use the in-memory profiler.

## Music

Screamer 2's music is its CD's audio.  The GOG release carries the whole disc
as `SCREAM2.bin` + `SCREAM2.cue`; the port cannot read the disc, but it plays
files named `track_02.ogg` … `track_09.ogg` from `screamer2/music`.

`tools/s2_music.py` extracts the CD-DA tracks from the BIN/CUE and re-encodes
them.  It contains no game data and never writes into the repository.

```sh
# with ffmpeg on PATH
python3 tools/s2_music.py --game "game_data/Screamer 2"

# no ffmpeg: use the Docker image
python3 tools/s2_music.py --game "game_data/Screamer 2" \
    --ffmpeg-docker jrottenberg/ffmpeg:4.4-alpine

# plain WAV, no encoder at all (the port reads it too; ~344 MB)
python3 tools/s2_music.py --game "game_data/Screamer 2" --format wav

# what is on the disc?
python3 tools/s2_music.py --game "game_data/Screamer 2" --list
```

The tool detects the sample byte order (standard CD-DA is big-endian, but
some BIN rips are little-endian), writes 44.1 kHz 16-bit stereo WAV, and
encodes OGG (`libvorbis -q:a 5`) or MP3.  `--tracks 2-9`, `--force`,
`--keep-wav` and `--out DIR` are available.  The output is the game's audio:
never commit it.  `stage.sh` copies existing music or runs this tool.

Screamer 1's music is FM (Nuked OPL3) and comes from its `DATA`; nothing has
to be extracted.

## Saves and logs

The launcher sets `HOME` and `OPENSCREAMER_HOME` to the install folder, so
`openscreamer.cfg`, records, championships, replays and ghosts stay in
`A30PORTS/OpenScreamer/`.  The last three runs' output is `log.txt`,
`log.1.txt`, `log.2.txt`.

## Layout of the A30 code

| File | What |
|---|---|
| `port/src/a30.[ch]` | present (GPU/CPU), rotation, signals, message screen |
| `port/src/a30_font8x8.h` | public-domain 8×8 font for the message screen |
| `port/src/a30_glibc.h` | `expf`/`powf` at glibc 2.4 versions (the A30 has 2.23) |
| `port/src/setup/` | the first-run extractor: ISO9660/BIN+CUE, containers, disc art, screen, copies |
| `port/src/setup/setup_main.c` | detection, menu, progress, WAV music, the copies |
| `port/a30/toolchain-a30.cmake` | ARMv7 hard-float, `-no-pie`, `-static-libgcc` |
| `port/a30/build.sh`, `stage.sh`, `deploy.sh` | cross-build, package, (confirmed) upload |
| `port/a30/probe.c` | picture/rotation test with no game data |
| `tools/s2_music.py` | CD music extraction and re-encoding |

The A30 work is on branch `a30`; the desktop and MiSTer builds are untouched.
