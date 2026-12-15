# OpenScreamer — Miyoo A30

A Miyoo A30 port of [OpenScreamer](https://github.com/ItsDanik/openscreamer), the
native SDL2 reimplementation of *Screamer* (Graffiti, 1995) and *Screamer 2*
(Milestone, 1996).

This repository is the A30 fork. The upstream project and its desktop releases
live here: **https://github.com/ItsDanik/openscreamer**

> [!IMPORTANT]
> **AI Disclosure — this project is built with AI coding agents.**
>
> OpenScreamer is a reverse-engineering and reimplementation project developed
> with AI coding agents under human direction, review, and hardware testing.
> The port-specific A30 code, build and packaging files, and this documentation
> were produced largely with AI assistance.
>
> AI-generated code can be incorrect, incomplete, or incompatible with your
> device or setup. Treat this port as experimental. The human maintainer is
> responsible for what is published here, but no warranty of any kind is
> provided. Review the code before relying on it in a way that matters to you.
>
> This project is **not** affiliated with, endorsed by, or supported by
> Graffiti, Milestone, Virgin Interactive, or the upstream maintainers.

## What this is

- A port of OpenScreamer to the **Miyoo A30** (Allwinner A33 ARMv7, Mali-400,
  480×640 portrait panel, glibc 2.23 / Linux 3.4, spruceOS).
- Both **Screamer** and **Screamer 2** in one entry, chosen on the first page.
- The games' 8-bit palette renderer with a GPU-scaled, rotated A30 present
  (with a CPU fallback).
- **No game data or copyrighted files are included.** You must supply your own
  copies of the games.
- Not affiliated with the games' publishers or rightsholders.

## A30 port features

- Both games' original menus, tracks, cars, championships, special modes,
  replays, records, sound and music, as implemented by OpenScreamer.
- First-run asset extraction from your own discs: Screamer ISO, or Screamer 2
  BIN + CUE with CD audio converted to WAV for playback.
- 4:3 picture on the 480×640 panel, at either 320×200 or 640×400.
- Controller-only operation, with the port's A30 button mapping, stick deadzone
  and HOME-button handling.
- Screamer 1's far-plane scenery fade (dissolve instead of pop-in), switchable
  as **FADE ON/OFF** in OPTIONS.
- On-device profiler readable from `/dev/shm` (see
  [`port/a30/README.md`](port/a30/README.md)).

## Install

### Game data

Game data is **not** included in the release zip. You need your own copies of
the original discs or game folders:

| Game | Accepted input |
| --- | --- |
| Screamer | Game folder with `DATA`, `GFX`, `CONFIG`; or a disc ISO image |
| Screamer 2 | Game folder with `DATA`, `GFX`, `ANIMS`, `CONFIG`; or a BIN + CUE image pair |

The launcher runs `openscreamer-setup` on first start. It looks for a disc
image inside `OpenScreamer/` or one level up in `A30PORTS/`, copies the games'
data into `OpenScreamer/screamer/` and `OpenScreamer/screamer2/`, and makes
Screamer 2's CD audio. Existing files of the same size and your `CONFIG` files
are left alone. The extractor also exits immediately when everything is
already installed.

1. Download `OpenScreamer-A30.zip` from this repository's
   [Releases](https://github.com/Zandengoff/OpenScreamer-a30/releases).
2. Extract it into `/mnt/SDCARD/Roms/A30PORTS/`.
3. Put your game disc image(s) in `A30PORTS/OpenScreamer/` or one level up in
   `A30PORTS/`, or supply prepared game folders as above.
4. Launch **OpenScreamer** from **Games → Ports**.

Expected layout:

```
A30PORTS/
  OpenScreamer.sh
  OpenScreamer/
    openscreamer
    openscreamer-setup
    BUILD.txt
    screamer/       DATA GFX CONFIG          (from your Screamer copy)
    screamer2/      DATA GFX ANIMS CONFIG    (from your Screamer 2 copy)
    music/          track_02..track_09.wav   (made by the extractor)
```

Saves, settings, replays and logs stay in `OpenScreamer/`.

## Controls

| A30 | Race | Menus |
| --- | --- | --- |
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

R2 and L2 are unmapped. The A30's shoulder wiring is swapped from SDL's names,
so the port presents **R1 as gear up and L1 as gear down**. The steering stick
has a deadzone of about 15% (`OS_A30_STICK_DEADZONE` overrides it).

**ENTER YOUR NAME** (both games): LEFT / RIGHT turn the alphabet, **A** takes
the letter and advances, **B** goes back, and the third letter taken finishes.
A previously kept name starts on its last letter.

**The A30 has no keyboard**: the port ignores keyboard events there and reads
the pad only. Screamer 2's CD player is its pause screen.

## Build from source

The A30 build runs in the shared `a30-toolchain:latest` Docker image, a GCC
13.3 ARM hard-float toolchain with the A30 root filesystem and SDL2 2.26.1.

```sh
./port/a30/build.sh        # -> port/a30/out/openscreamer and openscreamer-setup
./port/a30/package.py      # -> OpenScreamer-A30.zip (launcher + binaries + BUILD.txt)
```

Detailed build, packaging, controls, display and profiler notes:
[`port/a30/README.md`](port/a30/README.md)

## Known limitations

- OpenScreamer is still beta; expect rough edges and verify behaviour on your
  own device.
- Two-player and network modes, and the 65,000-colour versions, are not
  implemented.
- Game data, disc images and CD audio are never shipped here.
- On the A30 there is no keyboard input; the controller is the only input.
- The on-screen FPS counter was removed on A30; use the profiler instead.

## Credits

- [ItsDanik/openscreamer](https://github.com/ItsDanik/openscreamer) — the
  upstream reimplementation this port is built from.
- *Screamer* by Graffiti (later Milestone), *Screamer 2* by Milestone, published
  by Virgin Interactive Entertainment.
- [Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3) by Nuke.YKT for FM sound.
- `stb_vorbis` by Sean Barrett, `dr_mp3` / `dr_wav` by David Reid for audio
  decoding.

## License

GPL-3.0; see [`LICENSE`](LICENSE). This covers only the port's source, not the
games or their data. Third-party components keep their own licenses.
