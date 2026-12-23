#!/usr/bin/env python3
"""Copy /private/var from the phone (in TWRP): only the blocks HFS+ uses.  The phone is only read.

pull_var.py NUMBER        phone -> varNUMBER.runs.gz
pull_var.py -x FILE OUT   varNUMBER.runs.gz -> sparse disk image
"""
import gzip
import os
import struct
import subprocess
import sys

BS = 4096
DEV = "/dev/block/platform/sdio_emmc/by-name/userdata"
BLK = "/tmp/j3blk"


def used_runs(bm, total, gap=64):
    """Used blocks as [start, count]; free gaps of up to `gap` blocks are included."""
    runs = []
    for i in range(total):
        if not i & 7 and not bm[i >> 3]:
            continue
        if bm[i >> 3] >> (7 - (i & 7)) & 1:
            if runs and i - sum(runs[-1]) <= gap:
                runs[-1][1] = i - runs[-1][0] + 1
            else:
                runs.append([i, 1])
    return runs


def dd(runs):
    """tools/j3blk.c on the phone: BusyBox dd wraps at 4 GiB."""
    cmd = f"{BLK} r {DEV} " + " ".join(f"{s} {c}" for s, c in runs)
    return subprocess.Popen(["adb", "exec-out", cmd], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE)


def push_tool():
    src = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "out", "j3blk")
    if not os.path.exists(src):
        raise SystemExit("out/j3blk is missing: run make j3blk")
    subprocess.run(["adb", "push", src, BLK], check=True, stdin=subprocess.DEVNULL, capture_output=True)
    subprocess.run(["adb", "shell", "chmod 755 " + BLK], check=True, stdin=subprocess.DEVNULL)


def read(runs):
    p = dd(runs)
    data = p.stdout.read()
    if p.wait() or len(data) != BS * sum(c for _, c in runs):
        raise SystemExit(f"short read from the phone ({len(data)} bytes)")
    return data


def bitmap_extents(first):
    if first[1024:1026] != b"H+" or struct.unpack_from(">I", first, 1064)[0] != BS:
        raise SystemExit("no HFS+ volume in userdata")
    total = struct.unpack_from(">I", first, 1068)[0]
    ext = [struct.unpack_from(">2I", first, 1024 + 128 + 8 * i) for i in range(8)]
    return total, [e for e in ext if e[1]]


def pull(number):
    if subprocess.run(["adb", "get-state"], capture_output=True, text=True).stdout.strip() != "recovery":
        raise SystemExit("the phone is not in TWRP")
    out = f"var{number}.runs.gz"
    if os.path.exists(out):
        raise SystemExit(out + " already exists")
    push_tool()
    first = read([(0, 1)])
    total, ext = bitmap_extents(first)
    runs = used_runs(read(ext), total)
    want = sum(c for _, c in runs)
    print(f"volume {total * BS >> 20} MiB, copying {want * BS >> 20} MiB")
    p = dd(runs)
    with gzip.open(out + ".part", "wb", 6) as f:
        f.write(b"J3RUNS1\n")
        for s, c in runs:
            f.write(struct.pack("<QI", s, c))
            left = c * BS
            while left:
                d = p.stdout.read(min(left, 1 << 20))
                if not d:
                    raise SystemExit("the phone stopped sending")
                f.write(d)
                left -= len(d)
    if p.stdout.read(1) or p.wait() or read([(0, 1)]) != first:
        raise SystemExit("the copy is not consistent")
    if read([(total - 1, 1)])[BS - 1024:BS - 512][:2] != b"H+":
        raise SystemExit("the end of the volume is not where it should be")
    os.rename(out + ".part", out)
    print(out, os.path.getsize(out) >> 20, "MiB: complete")


def unpack(src, dst):
    with (gzip.open if src.endswith(".gz") else open)(src, "rb") as f, open(dst, "r+b" if os.path.exists(dst) else "wb") as o:
        if f.read(8) != b"J3RUNS1\n":
            raise SystemExit("not a runs file")
        total = 0
        while True:
            h = f.read(12)
            if not h:
                break
            s, c = struct.unpack("<QI", h)
            o.seek(s * BS)
            for _ in range(c):
                d = f.read(BS)
                if len(d) != BS:
                    raise SystemExit("file is cut off")
                o.write(d)
        o.flush()
    with open(dst, "r+b") as o:
        total = bitmap_extents(o.read(BS))[0]
        o.truncate(total * BS)


if __name__ == "__main__":
    if len(sys.argv) == 2 and sys.argv[1].isdigit():
        pull(sys.argv[1])
    elif len(sys.argv) == 4 and sys.argv[1] == "-x":
        unpack(sys.argv[2], sys.argv[3])
    else:
        raise SystemExit(__doc__)
