#!/usr/bin/env python3
"""Grow the non-journaled HFS+ image of /private/var to a larger volume.

hfs_grow.py IMAGE NEW_BLOCKS OUT.runs    (IMAGE is only read)
Writes just the changed 4 KiB blocks: 'J3RUNS1\\n', then per run <QI first block, count> and the data.
The new bitmap goes to free space, so the old header and bitmap stay valid until the header is written;
the header block is therefore the last run.
"""
import struct
import sys

BS = 4096


def header(img):
    img.seek(1024)
    h = bytearray(img.read(512))
    sig, ver, attr = struct.unpack_from(">2sHI", h)
    bs, total, free = struct.unpack_from(">3I", h, 40)
    if sig != b"H+" or ver != 4 or bs != BS or attr & 0x2000 or not attr & 0x100 and attr != 0x80000000:
        raise SystemExit(f"not a clean non-journaled HFS+ volume: {sig} {ver} attr={attr:#x} bs={bs}")
    return h, total, free


def fork(h, off):
    size, _, blocks = struct.unpack_from(">QII", h, off)
    ext = [struct.unpack_from(">2I", h, off + 16 + 8 * i) for i in range(8)]
    ext = [e for e in ext if e[1]]
    if sum(c for _, c in ext) != blocks:
        raise SystemExit("system file continues in the extents file: not supported")
    return size, ext


def read_fork(img, h, off):
    size, ext = fork(h, off)
    out = b""
    for s, c in ext:
        img.seek(s * BS)
        out += img.read(c * BS)
    return out[:size]


def bit(b, i):
    return b[i >> 3] >> (7 - (i & 7)) & 1


def setbits(b, start, count, v):
    for i in range(start, start + count):
        m = 0x80 >> (i & 7)
        b[i >> 3] = b[i >> 3] | m if v else b[i >> 3] & ~m


def grow(img, new):
    h, old, free = header(img)
    if new <= old:
        raise SystemExit("new size is not larger")
    _, ext = fork(h, 112)
    bm = bytearray(read_fork(img, h, 112)[:(old + 7) // 8])
    if sum(bin(x).count("1") for x in bm) != old - free:
        raise SystemExit("bitmap and free count differ: check the volume first")
    n = (new + BS * 8 - 1) // (BS * 8)
    bm += bytes(n * BS - len(bm))
    setbits(bm, old - 1, 1, 0)          # the old second header
    at = run = 0
    for i in range(old - 1):            # a free place for the new bitmap
        run = 0 if bit(bm, i) else run + 1
        if run == n:
            at = i - n + 1
            break
    if not at:
        raise SystemExit("no room for the new bitmap")
    for s, c in ext:
        setbits(bm, s, c, 0)
    setbits(bm, at, n, 1)
    setbits(bm, new - 1, 1, 1)
    used = sum(bin(x).count("1") for x in bm)
    struct.pack_into(">2I", h, 44, new, new - used)
    struct.pack_into(">QII", h, 112, n * BS, BS, n)
    h[128:192] = struct.pack(">2I", at, n) + bytes(56)
    img.seek(0)
    first = bytearray(img.read(BS))
    first[1024:1536] = h
    last = bytearray(BS)
    last[BS - 1024:BS - 512] = h
    return [(at, bytes(bm)), (new - 1, bytes(last)), (0, bytes(first))]


def write_runs(path, runs):
    with open(path, "wb") as f:
        f.write(b"J3RUNS1\n")
        for start, data in runs:
            f.write(struct.pack("<QI", start, len(data) // BS) + data)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    with open(sys.argv[1], "rb") as image:
        result = grow(image, int(sys.argv[2], 0))
    write_runs(sys.argv[3], result)
    print("changed runs:", [(s, len(d) // BS) for s, d in result])
