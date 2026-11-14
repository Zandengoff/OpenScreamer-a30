#!/usr/bin/env python3
"""
s2_music.py - make Screamer 2's CD music files from the game's own BIN/CUE.

Screamer 2's music was the audio tracks of its CD.  The port has no CD
drive: it plays files named

    music/track_02.ogg   ... track_09.ogg     (.mp3 and .wav work too)

from the game's folder.  This tool reads the CUE sheet and the single BIN
image that a GOG/disc copy of Screamer 2 carries, extracts the CD-DA tracks
(big-endian 16-bit stereo, 44.1 kHz) and writes them as WAV, then optionally
re-encodes them with ffmpeg.

The game's audio is its own: the files this tool makes are never part of the
repository.  The tool itself contains no game data.

Examples
--------
    # what is in the image?
    python3 tools/s2_music.py --game "game_data/Screamer 2" --list

    # OGG, the port's preferred and smallest form (ffmpeg on PATH)
    python3 tools/s2_music.py --game "game_data/Screamer 2"

    # no ffmpeg here: extract plain WAV (the port reads WAV too)
    python3 tools/s2_music.py --game "game_data/Screamer 2" --format wav

    # use the ffmpeg Docker image when ffmpeg is not installed
    python3 tools/s2_music.py --game "game_data/Screamer 2" \
        --ffmpeg-docker jrottenberg/ffmpeg:4.4-alpine

    # one track, into another folder
    python3 tools/s2_music.py --cue "game_data/Screamer 2/SCREAM2.cue" \
        --tracks 2 --out /tmp/music --format wav --keep-wav
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import wave
from dataclasses import dataclass, field
from pathlib import Path

SECTOR = 2352
SAMPLE_RATE = 44100
CHANNELS = 2
BYTES_PER_FRAME = CHANNELS * 2          # 16-bit stereo


@dataclass
class Track:
    number: int
    kind: str                            # AUDIO, MODE1/2352, ...
    file: str
    index01: int | None = None
    index00: int | None = None
    pregap: int = 0
    line: int = 0

    @property
    def is_audio(self):
        return self.kind.upper() == "AUDIO"

    @property
    def start(self):
        return self.index01 if self.index01 is not None else self.index00


@dataclass
class Cue:
    path: Path
    tracks: list = field(default_factory=list)
    files: dict = field(default_factory=dict)   # name -> Path


def msf(text):
    m = re.fullmatch(r"(\d+):(\d{2}):(\d{2})", text.strip())
    if not m:
        raise ValueError("bad time %r (want mm:ss:ff)" % text)
    minute, second, frame = (int(x) for x in m.groups())
    if second >= 60 or frame >= 75:
        raise ValueError("bad time %r" % text)
    return (minute * 60 + second) * 75 + frame


def read_cue(path):
    cue = Cue(path)
    text = path.read_text(encoding="utf-8", errors="replace")
    current = None
    current_file = None
    for lineno, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.upper().startswith("REM"):
            continue
        m = re.match(r'FILE\s+(?:"([^"]+)"|(\S+))\s+(\S+)', line, re.I)
        if m:
            name = m.group(1) or m.group(2)
            current_file = name
            cue.files[name] = path.parent / name
            continue
        m = re.match(r"TRACK\s+(\d+)\s+(\S+)", line, re.I)
        if m:
            if not current_file:
                raise SystemExit("cue: TRACK before FILE at line %d" % lineno)
            current = Track(int(m.group(1)), m.group(2), current_file, line=lineno)
            cue.tracks.append(current)
            continue
        if current is None:
            continue
        m = re.match(r"INDEX\s+(\d+)\s+(\d+:\d{2}:\d{2})", line, re.I)
        if m:
            number, at = int(m.group(1)), msf(m.group(2))
            if number == 0:
                current.index00 = at
            elif number == 1:
                current.index01 = at
            continue
        m = re.match(r"PREGAP\s+(\d+:\d{2}:\d{2})", line, re.I)
        if m:
            current.pregap = msf(m.group(1))
            continue
    for t in cue.tracks:
        if not t.file:
            raise SystemExit("cue: track %d has no FILE" % t.number)
        if t.start is None:
            raise SystemExit("cue: track %d has no INDEX 01" % t.number)
    return cue


def audio_ranges(cue):
    """(track, file path, first sector, end sector) for every audio track."""
    out = []
    for i, t in enumerate(cue.tracks):
        if not t.is_audio:
            continue
        path = cue.files[t.file]
        size = path.stat().st_size
        if size % SECTOR:
            print("warning: %s is %d bytes, not a whole number of 2352-byte sectors"
                  % (path.name, size), file=sys.stderr)
        end = size // SECTOR
        for later in cue.tracks[i + 1:]:
            if later.file == t.file and later.start is not None:
                end = later.start
                break
        start = t.start
        if start >= end:
            print("warning: track %02d is empty" % t.number, file=sys.stderr)
            continue
        if end * SECTOR > size:
            print("warning: track %02d runs past the end of %s" % (t.number, path.name),
                  file=sys.stderr)
            end = size // SECTOR
        out.append((t.number, path, start, end))
    return out


def swap16(data):
    """Swap the two bytes of every 16-bit sample (big-endian -> little-endian)."""
    out = bytearray(len(data))
    out[0::2] = data[1::2]
    out[1::2] = data[0::2]
    return bytes(out)


def detect_byte_order(path, first):
    """CD-DA is big-endian, but some BIN rips store little-endian PCM.

    Read a little audio and see which interpretation looks like music: read
    the wrong way round, 16-bit audio turns into noise, whose sign changes
    about every sample (a zero-crossing rate near 50%).  Big-endian is the
    default when both look alike (silence, say).
    """
    import struct
    with open(path, "rb") as f:
        f.seek(first * SECTOR)
        raw = f.read(256 * SECTOR)
    if len(raw) < 2 * SECTOR:
        return "be"
    def zcr(data):
        s = struct.unpack("<%dh" % (len(data) // 2), data)
        if len(s) < 2:
            return 1.0
        return sum(1 for a, b in zip(s, s[1:]) if (a < 0) != (b < 0)) / (len(s) - 1)
    z_le = zcr(raw)                    # raw bytes read as little-endian
    z_be = zcr(swap16(raw))            # raw bytes swapped to little-endian
    if abs(z_le - 0.5) < abs(z_be - 0.5):
        return "be"
    return "le"


def extract_wav(path, first, end, out_path, byte_order):
    frames = (end - first) * (SECTOR // BYTES_PER_FRAME)
    with open(path, "rb") as src, wave.open(str(out_path), "wb") as dst:
        dst.setnchannels(CHANNELS)
        dst.setsampwidth(2)
        dst.setframerate(SAMPLE_RATE)
        src.seek(first * SECTOR)
        left = end - first
        while left:
            take = min(left, 1024)
            data = src.read(take * SECTOR)
            if not data:
                break
            if len(data) % SECTOR:
                data = data[:len(data) - len(data) % SECTOR]
            dst.writeframes(swap16(data) if byte_order == "be" else data)
            left -= take
    return frames


def fmt_duration(frames):
    sec = frames / SAMPLE_RATE
    whole = int(sec)
    frac = int(round((sec - whole) * 100))
    if frac == 100:
        whole += 1
        frac = 0
    return "%d:%02d.%02d" % (whole // 60, whole % 60, frac)


def parse_tracks(text):
    out = set()
    for part in text.split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            a, b = part.split("-", 1)
            out.update(range(int(a), int(b) + 1))
        else:
            out.add(int(part))
    return out


def find_ffmpeg(explicit):
    if explicit:
        return explicit
    found = shutil.which("ffmpeg")
    return found


def encode(ffmpeg, docker_image, workdir, wav_name, out_name, kind, quality):
    if docker_image:
        cmd = ["docker", "run", "--rm", "--entrypoint", "ffmpeg",
               "--user", "%d:%d" % (os.getuid(), os.getgid()),
               "-v", "%s:/m" % str(Path(workdir).resolve()), "-w", "/m",
               docker_image]
    else:
        cmd = [ffmpeg]
    cmd += ["-hide_banner", "-loglevel", "error", "-y", "-i", wav_name]
    if kind == "ogg":
        cmd += ["-c:a", "libvorbis", "-q:a", str(quality)]
    elif kind == "mp3":
        cmd += ["-c:a", "libmp3lame", "-b:a", "%dk" % quality]
    else:
        raise SystemExit("unknown format %r" % kind)
    cmd += [out_name]
    subprocess.run(cmd, cwd=str(workdir), check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[1],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", default=None,
                    help="the game folder holding the CUE/BIN (default: game_data/Screamer 2)")
    ap.add_argument("--cue", default=None, help="use this CUE sheet")
    ap.add_argument("--out", default=None, help="where the music goes (default: <game>/music)")
    ap.add_argument("--format", choices=("ogg", "mp3", "wav"), default="ogg",
                    help="output kind (default: ogg)")
    ap.add_argument("--quality", type=int, default=None,
                    help="OGG quality 0-10 (default 5) or MP3 kbit/s (default 192)")
    ap.add_argument("--tracks", default=None,
                    help="tracks to take, e.g. 2-9 or 2,3,7 (default: every audio track)")
    ap.add_argument("--list", action="store_true", help="only list the tracks")
    ap.add_argument("--force", action="store_true", help="replace files that are already there")
    ap.add_argument("--keep-wav", action="store_true", help="keep the extracted WAV too")
    ap.add_argument("--byte-order", choices=("auto", "be", "le"), default="auto",
                    help="CD-DA sample order: be (standard), le (some BIN rips), "
                         "or auto (default: detect)")
    ap.add_argument("--ffmpeg", default=None, help="the ffmpeg program (default: from PATH)")
    ap.add_argument("--ffmpeg-docker", default=None,
                    help="run ffmpeg in this Docker image instead of on PATH")
    args = ap.parse_args()

    if args.cue:
        cue_path = Path(args.cue)
    else:
        game = Path(args.game) if args.game else Path("game_data/Screamer 2")
        if not game.is_dir():
            game = Path("screamer2")
        if not game.is_dir():
            raise SystemExit("no game folder (use --game DIR or --cue FILE)")
        cues = sorted([p for p in game.iterdir() if p.suffix.lower() == ".cue"])
        if len(cues) != 1:
            raise SystemExit("expected one .cue in %s, found %d (use --cue FILE)"
                             % (game, len(cues)))
        cue_path = cues[0]
        if not args.out:
            args.out = str(game / "music")
    if not args.out:
        args.out = str(cue_path.parent / "music")
    cue = read_cue(cue_path)
    ranges = audio_ranges(cue)
    if args.tracks:
        want = parse_tracks(args.tracks)
        ranges = [r for r in ranges if r[0] in want]

    if args.list:
        print("cue: %s" % cue_path)
        for number, path, first, end in ranges:
            sectors = end - first
            print("  track %02d  %-40s  %8d sectors  %s  (%s)"
                  % (number, path.name, sectors,
                     fmt_duration(sectors * SECTOR // BYTES_PER_FRAME),
                     "%.1f MB" % (sectors * SECTOR / 1e6)))
        return 0

    outdir = Path(args.out)
    outdir.mkdir(parents=True, exist_ok=True)
    quality = args.quality
    if quality is None:
        quality = 5 if args.format != "mp3" else 192
    ffmpeg = find_ffmpeg(args.ffmpeg)
    if args.ffmpeg_docker and args.format != "wav" and not shutil.which("docker"):
        raise SystemExit("--ffmpeg-docker needs docker on PATH")
    if args.format != "wav" and not (args.ffmpeg_docker or ffmpeg):
        raise SystemExit("ffmpeg was not found; install it, use --ffmpeg-docker IMAGE, "
                         "or use --format wav (the port reads WAV too)")

    byte_order = args.byte_order
    if byte_order == "auto":
        if not ranges:
            raise SystemExit("no audio tracks to extract")
        byte_order = detect_byte_order(ranges[0][1], ranges[0][2])
        print("CD audio byte order: %s (detected)"
              % ("big-endian" if byte_order == "be" else "little-endian"))

    made = 0
    for number, path, first, end in ranges:
        final = outdir / ("track_%02d.%s" % (number, args.format))
        if final.exists() and final.stat().st_size > 0 and not args.force:
            print("track %02d: %s is already there (use --force to replace)" % (number, final))
            continue
        wav = outdir / ("track_%02d.wav" % number)
        if args.format == "wav":
            wav = final
        frames = extract_wav(path, first, end, wav, byte_order)
        print("track %02d: %s (%s, %.1f MB)"
              % (number, wav.name, fmt_duration(frames), wav.stat().st_size / 1e6))
        if args.format == "wav":
            made += 1
            continue
        try:
            encode(ffmpeg, args.ffmpeg_docker, outdir, wav.name, final.name,
                   args.format, quality)
        finally:
            if not args.keep_wav and wav.exists() and wav != final:
                wav.unlink()
        if not final.exists() or final.stat().st_size == 0:
            raise SystemExit("ffmpeg made no %s" % final)
        print("          -> %s (%.1f MB)" % (final.name, final.stat().st_size / 1e6))
        made += 1

    print("%d track(s) in %s" % (made, outdir))
    return 0


if __name__ == "__main__":
    sys.exit(main())
