#!/usr/bin/env python3
"""Pack the pictures in each .png or .icns FILE as small as they go, dot for dot the same. macOS writes them in a hurry.

An .icns holds a size twice, as 256 points and as 128 for a sharp display. One of them is enough: macOS looks for the dots."""
import struct
import sys
import zlib
from pathlib import Path

PNG = b"\x89PNG\r\n\x1a\n"


def smaller(png):
    """The same picture, its rows still told apart the way that they are."""
    at, chunks, rows = len(PNG), [], b""
    while at < len(png):
        size, name = struct.unpack(">I4s", png[at : at + 8])
        body = png[at + 8 : at + 8 + size]
        if name == b"IDAT":
            rows += body
        else:
            chunks.append((name, body))
        at += size + 12
    dots = zlib.decompress(rows)
    tries = [zlib.compressobj(9, zlib.DEFLATED, 15, memory, how) for memory in (8, 9) for how in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED)]
    best = min((t.compress(dots) + t.flush() for t in tries), key=len)
    chunks.insert(len(chunks) - 1, (b"IDAT", best))
    told = (struct.pack(">I", len(b)) + n + b + struct.pack(">I", zlib.crc32(n + b)) for n, b in chunks)
    made = PNG + b"".join(told)
    return made if len(made) < len(png) else png


def pack(data):
    if data.startswith(PNG):
        return smaller(data)
    at, kept = 8, {}
    while at < len(data):
        name, size = struct.unpack(">4sI", data[at : at + 8])
        body = data[at + 8 : at + size]
        body = smaller(body) if body.startswith(PNG) else body
        # The one for an ordinary display comes later in the file, and names the size in dots.
        kept = {n: b for n, b in kept.items() if b != body}
        kept[name] = body
        at += size
    parts = b"".join(struct.pack(">4sI", n, len(b) + 8) + b for n, b in kept.items())
    return struct.pack(">4sI", b"icns", len(parts) + 8) + parts


for path in map(Path, sys.argv[1:]):
    before = path.read_bytes()
    after = pack(before)
    path.write_bytes(after)
    print(f"{path}: {len(before)} -> {len(after)} bytes")
