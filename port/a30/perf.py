#!/usr/bin/env python3
"""
perf.py - read OpenScreamer's A30 profiler while it runs.

The A30 build keeps its counters in a 96-byte struct in /dev/shm (tmpfs, so
RAM, never the SD card).  Nothing is written to log.txt.  This copies that
struct over SSH and prints it:

    ./port/a30/perf.py
    ./port/a30/perf.py --watch 20

It needs the usual helper (~/a30build/scp_x); set A30_SCPX to another one.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time

MAGIC = 0x4F533350          # "OS3P"
FMT = "<24I"                # a30_perf_t: 24 uint32 = 96 bytes
SIZE = struct.calcsize(FMT)

# fields, in order
(magic, version, frames, fps_x100,
 frame_last, frame_mean, frame_max,
 work_last, work_mean, work_max,
 present_last, present_mean, present_max,
 width, height, game, flags, rotation, uptime) = range(19)


def fetch(scp, host, remote):
    tmpdir = tempfile.mkdtemp(prefix="a30perf-")
    try:
        cmd = ["python3", scp, "%s:%s" % (host, remote), tmpdir]
        r = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           timeout=30)
        if r.returncode != 0:
            return None
        path = os.path.join(tmpdir, os.path.basename(remote))
        if not os.path.exists(path):
            return None
        with open(path, "rb") as f:
            return f.read(SIZE)
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)


def show(data, redraw=False):
    v = struct.unpack(FMT, data)
    if v[magic] != MAGIC:
        print("bad magic 0x%08x (is the game running the A30 profiler build?)" % v[magic])
        return False
    rot = v[rotation]
    if rot >= 0x80000000:
        rot -= 0x100000000
    flags = v[flags]
    how = ("vsync " if flags & 1 else "") + ("gpu" if flags & 2 else "cpu")
    line = ("frames %-8u fps %6.2f | frame %6.2f ms (mean %6.2f max %6.2f) | "
            "work %6.2f ms (mean %6.2f max %6.2f) | present %6.2f ms | "
            "%ux%u game %u %s rot %+d | up %us"
            % (v[frames], v[fps_x100] / 100.0,
               v[frame_last] / 1000.0, v[frame_mean] / 1000.0, v[frame_max] / 1000.0,
               v[work_last] / 1000.0, v[work_mean] / 1000.0, v[work_max] / 1000.0,
               v[present_last] / 1000.0,
               v[width], v[height], v[game], how, rot, v[uptime]))
    print(("\r" if redraw else "") + line, end="" if redraw else "\n", flush=True)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[1])
    ap.add_argument("--watch", type=float, default=0,
                    help="keep reading; seconds between reads (0: once)")
    ap.add_argument("--for", dest="seconds", type=float, default=0,
                    help="with --watch, stop after this many seconds")
    ap.add_argument("--host", default=os.environ.get("A30_HOST", "spruce@192.168.0.119"))
    ap.add_argument("--file", default="/dev/shm/openscreamer-perf")
    ap.add_argument("--scp", default=os.environ.get("A30_SCPX", "/home/zan/a30build/scp_x"))
    args = ap.parse_args()

    if not os.path.exists(args.scp):
        sys.exit("missing %s (set A30_SCPX)" % args.scp)

    started = time.time()
    first = True
    while True:
        data = fetch(args.scp, args.host, args.file)
        if data is None or len(data) < SIZE:
            print("cannot read %s:%s (is OpenScreamer running?)" % (args.host, args.file),
                  file=sys.stderr)
            if not args.watch:
                return 1
        else:
            if not show(data, redraw=bool(args.watch) and not first):
                return 1
            first = False
        if not args.watch:
            return 0
        if args.seconds and time.time() - started >= args.seconds:
            if args.watch:
                print()
            return 0
        time.sleep(max(0.2, args.watch))


if __name__ == "__main__":
    sys.exit(main())
