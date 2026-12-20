#!/usr/bin/env python3
"""Flash a raw image to an SM-J320FN internal-eMMC partition over USB (adb).

No microSD and no /sdcard are used: TWRP runs the device-side `dd` and the
image is streamed from the host over the adb shell pipe.  Only partitions in
j3ptable.WRITABLE can be targeted; bootloader/modem/EFS/PARAM partitions are
always refused.  After writing, the first and last 64 KiB of the image are
read back with `adb exec-out dd` and compared.

Requires TWRP (or a rooted boot) with adb and the partition symlinks under
/dev/block/platform/sdio_emmc/by-name/.
"""

import argparse
import hashlib
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import j3ptable  # noqa: E402

BYNAME = "/dev/block/platform/sdio_emmc/by-name/"


def adb_cmd(args, stdin=None):
    return subprocess.run(["adb"] + args, stdin=stdin)


def readback(partition: str, byte_offset: int, length: int) -> bytes:
    """Read length bytes at byte_offset from the partition (aligned to 4 KiB)."""
    if byte_offset % 4096 != 0:
        raise ValueError("readback offset must be 4 KiB aligned")
    if byte_offset + length > j3ptable.part_size(partition):
        raise ValueError("readback range exceeds partition size")
    # by-name/<part> is already the partition block device (mmcblk0pNN);
    # do not add the GPT first_lba again.
    blocks = (length + 4095) // 4096
    dev = f"{BYNAME}{partition}"
    cmd = (f"dd if={dev} bs=4096 skip={byte_offset // 4096} count={blocks} "
           f"2>/dev/null")
    res = subprocess.run(["adb", "exec-out", cmd], stdout=subprocess.PIPE,
                         check=True)
    return res.stdout


def flash(partition: str, image_path: str, skip_verify=False) -> int:
    if partition in j3ptable.PROTECTED or partition not in j3ptable.WRITABLE:
        raise SystemExit(
            f"refusing to flash {partition!r}: only {sorted(j3ptable.WRITABLE)} "
            f"are allowed")
    size = os.path.getsize(image_path)
    cap = j3ptable.part_size(partition)
    if size > cap:
        raise SystemExit(
            f"image is {size} bytes but {partition} is only {cap} bytes")
    if size == 0:
        raise SystemExit("refusing to flash an empty image")

    dev = f"{BYNAME}{partition}"
    print(f"flashing {image_path} ({size} bytes) -> {partition} ({dev}), "
          f"capacity {cap} bytes")
    # TWRP adbd does not accept binary stdin through `adb shell`; stream the
    # image through `adb exec-in` (same channel the sparse flasher uses).
    with open(image_path, "rb") as f:
        res = subprocess.run(["adb", "exec-in", f"dd of={dev} bs=4096"],
                             stdin=f)
    if res.returncode != 0:
        print("adb exec-in/dd failed", file=sys.stderr)
        return 1
    if adb_cmd(["shell", "sync"]).returncode != 0:
        return 1

    if not skip_verify:
        with open(image_path, "rb") as f:
            image = f.read()
        if size <= 16 * 1024 * 1024:
            # Small partitions (KERNEL): verify every byte of the image.
            back = readback(partition, 0, size)[:size]
            if back != image:
                print(f"VERIFY FAILED: readback {len(back)} bytes differs "
                      f"from image", file=sys.stderr)
                return 2
            print(f"verified all {size} bytes "
                  f"(sha256 {hashlib.sha256(image).hexdigest()[:16]}...)")
        else:
            # Large images: read back up to 64 KiB from start and end.
            # dd works in 4 KiB blocks, so both windows start on 4 KiB
            # boundaries; image size need not be 512/4096 aligned.
            n = min(65536, size)
            head = image[:n]
            tail_start = ((size - n) // 4096) * 4096 if size > n else 0
            tail_len = size - tail_start
            back_head = readback(partition, 0, n)[:n]
            back_tail = readback(partition, tail_start, tail_len)[:tail_len]
            if back_head != head or back_tail != image[tail_start:size]:
                print("VERIFY FAILED: readback differs from image",
                      file=sys.stderr)
                return 2
            print(f"verified {n} bytes at head and {tail_len} bytes at tail "
                  f"(sha256 {hashlib.sha256(head).hexdigest()[:16]}...)")
    print("done")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("partition", help="GPT partition name (e.g. KERNEL)")
    ap.add_argument("image", help="raw image file")
    ap.add_argument("--skip-verify", action="store_true")
    args = ap.parse_args()
    return flash(args.partition, args.image, args.skip_verify)


if __name__ == "__main__":
    sys.exit(main())
