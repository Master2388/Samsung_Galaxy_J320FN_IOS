#!/usr/bin/env python3
"""Sparse-flash an updated eMMC image using TWRP adb exec-in.

Compares two same-sized raw images and writes only the 4 KiB blocks that
differ in the new image (relative to a stock/reference image) to an
allowed GPT partition.  Useful when a 2 GiB rootfs only changed a few
dozen blocks, avoiding a full 2 GiB USB stream.

Usage: j3flash_diff.py PARTITION OLD_IMAGE NEW_IMAGE
Requires TWRP (adb devices shows recovery).  Refuses protected partitions.
"""
import hashlib
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import j3ptable  # noqa: E402

BS = 4096
BYNAME = "/dev/block/platform/sdio_emmc/by-name/"


def main():
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    part, oldp, newp = sys.argv[1:]
    if part in j3ptable.PROTECTED or part not in j3ptable.WRITABLE:
        raise SystemExit(f"refusing to write protected/unknown partition {part!r}")
    size = os.path.getsize(newp)
    if os.path.getsize(oldp) != size:
        raise SystemExit("old and new image sizes differ")
    if size > j3ptable.part_size(part):
        raise SystemExit("new image does not fit partition")
    if size % BS:
        raise SystemExit("image must be 4 KiB aligned")
    dev = BYNAME + part
    a = open(oldp, "rb")
    b = open(newp, "rb")
    runs = []
    changed = 0
    blk = 0
    while True:
        x = a.read(BS * 1024)
        y = b.read(BS * 1024)
        if not x and not y:
            break
        assert len(x) == len(y)
        for off in range(0, len(x), BS):
            if x[off:off + BS] != y[off:off + BS]:
                changed += 1
                if runs and runs[-1][1] + 1 == blk:
                    runs[-1][1] = blk
                else:
                    runs.append([blk, blk])
            blk += 1
    print(f"{part}: {changed}/{blk} blocks differ, {len(runs)} contiguous runs")
    for start, end in runs:
        n = end - start + 1
        b.seek(start * BS)
        data = b.read(n * BS)
        cmd = f"dd of={dev} bs={BS} seek={start}"
        p = subprocess.run(["adb", "exec-in", cmd], input=data,
                           capture_output=True)
        if p.returncode != 0:
            raise SystemExit(f"write failed at block {start}: {p.stderr[-200:]!r}")
        print(f"  wrote blocks {start}..{end} ({len(data)} bytes)")
    subprocess.run(["adb", "shell", "sync"], check=True)
    # Verify every written run by reading back through exec-out.
    b2 = open(newp, "rb")
    for start, end in runs:
        n = end - start + 1
        b2.seek(start * BS)
        want = b2.read(n * BS)
        r = subprocess.run(
            ["adb", "exec-out", f"dd if={dev} bs={BS} skip={start} count={n} 2>/dev/null"],
            capture_output=True)
        if r.returncode != 0 or r.stdout != want:
            raise SystemExit(f"VERIFY FAILED at blocks {start}..{end} "
                             f"(got {len(r.stdout)} bytes)")
    print(f"verified {changed} blocks ({changed * BS} bytes), "
          f"sha256(new)={hashlib.sha256(open(newp, 'rb').read()).hexdigest()[:16]}...")
    return 0


if __name__ == "__main__":
    sys.exit(main())
