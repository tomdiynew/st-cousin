#!/usr/bin/env python3
"""Pack the user manual into build/manual.bin for the board's "roms" partition (256 KB), served at /m/<name>.

    manual/manual-<lang>.html   one HTML fragment per language (en, zh, uk), stored gzipped
    manual/img/*                pictures (tools/manual_shots.sh makes them)

Upload: tools/push.sh manual. Layout: see main/manual.c.
"""
import glob
import gzip
import os
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
LIMIT = 0x40000


def main():
    files = []
    for f in sorted(glob.glob(os.path.join(ROOT, "manual", "manual-*.html"))):
        files.append((os.path.basename(f) + ".gz", gzip.compress(open(f, "rb").read(), 9, mtime=0)))
    # the Claude Code hook + its installer, raw (curl | sh must get plain text)
    files.append(("claude-install.sh", open(os.path.join(ROOT, "tools", "claude", "install.sh"), "rb").read()))
    files.append(("st-cousin-hook.py", open(os.path.join(ROOT, "tools", "claude", "st-cousin-hook.py"), "rb").read()))
    for f in sorted(glob.glob(os.path.join(ROOT, "manual", "img", "*"))):
        files.append((os.path.basename(f), open(f, "rb").read()))
    head = 8 + 36 * len(files)
    out, off = bytearray(), head
    table = bytearray(b"DBMN" + struct.pack("<I", len(files)))
    for name, data in files:
        assert len(name) < 28, name
        table += name.encode().ljust(28, b"\0") + struct.pack("<II", off, len(data))
        out += data
        off += len(data)
    blob = bytes(table) + bytes(out)
    path = os.path.join(ROOT, "build", "manual.bin")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(blob)
    for name, data in files:
        print("%-28s %7d" % (name, len(data)))
    print("total %d bytes of %d (%d%%)" % (len(blob), LIMIT, len(blob) * 100 // LIMIT))
    if len(blob) > LIMIT:
        sys.exit("too big for the partition")


main()
