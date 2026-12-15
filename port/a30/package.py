#!/usr/bin/env python3
"""Package an A30 build into a release zip.

The archive uses the A30PORTS layout: the launcher sits next to the
``OpenScreamer/`` folder holding the ARM binaries.  Game data is never
packaged; the launcher's first-run extractor does that from the user's own
discs.

Contents:
    OpenScreamer.sh
    OpenScreamer/openscreamer
    OpenScreamer/openscreamer-setup
    BUILD.txt

Usage: package.py [OUT.zip]
"""
import hashlib
import os
import sys
import time
import zipfile

GAME_DIR = "OpenScreamer"
LAUNCHER_NAME = "OpenScreamer.sh"


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    here = os.path.join(root, "port", "a30")
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "OpenScreamer-A30.zip")

    binary = os.path.join(here, "out", "openscreamer")
    setup = os.path.join(here, "out", "openscreamer-setup")
    launcher = os.path.join(here, "launcher", LAUNCHER_NAME)

    entries = [
        (LAUNCHER_NAME, launcher),
        (f"{GAME_DIR}/openscreamer", binary),
        (f"{GAME_DIR}/openscreamer-setup", setup),
    ]
    missing = [name for name, path in entries if not os.path.exists(path)]
    if missing:
        print("missing files: " + ", ".join(missing), file=sys.stderr)
        print("run ./port/a30/build.sh first", file=sys.stderr)
        return 1

    md5 = hashlib.md5(open(binary, "rb").read()).hexdigest()
    size = os.path.getsize(binary)
    setup_md5 = hashlib.md5(open(setup, "rb").read()).hexdigest()
    setup_size = os.path.getsize(setup)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, path in entries:
            z.write(path, name)
        z.writestr(
            "BUILD.txt",
            f"OpenScreamer A30 build\n"
            f"binary md5 {md5}\nbinary size {size}\n"
            f"setup md5 {setup_md5}\nsetup size {setup_size}\n"
            f"packed {time.strftime('%Y-%m-%d %H:%M')}\n",
        )
    print(f"packaged {out} ({os.path.getsize(out)} bytes, binary md5 {md5})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
