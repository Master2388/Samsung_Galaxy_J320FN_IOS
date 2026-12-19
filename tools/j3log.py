#!/usr/bin/env python3
"""Decode the J3BOOT persistent RAM log.

Dump 0x9ff00000..0x9ff3ffff from the phone (e.g. in TWRP:
    dd if=/dev/mem of=/sdcard/j3log.bin bs=4096 skip=655360 count=64
or via a future ramoops driver) and pass the file here.
"""

import struct
import sys

MAGIC = 0x474C334A  # "J3LG"
HDR_FMT = "<6I"     # magic, version, ring_size, write_pos, restarts, last_exc
HDR_LEN = 64


def decode(data: bytes):
    if len(data) < HDR_LEN:
        raise ValueError("dump shorter than 64-byte header")
    magic, version, ring_size, write_pos, restarts, last_exc = \
        struct.unpack_from(HDR_FMT, data, 0)
    if magic != MAGIC:
        raise ValueError(f"bad magic 0x{magic:08x}")
    if ring_size == 0 or HDR_LEN + ring_size > len(data):
        raise ValueError("ring_size out of range for dump")
    ring = data[HDR_LEN:HDR_LEN + ring_size]
    total = min(write_pos, ring_size)
    start = (write_pos - total) % ring_size
    text = bytes(ring[(start + i) % ring_size] for i in range(total))
    info = {
        "version": version,
        "ring_size": ring_size,
        "write_pos": write_pos,
        "restarts": restarts,
        "last_exc": last_exc,
    }
    return info, text


def main(argv):
    if len(argv) != 2:
        print("usage: j3log.py RAMLOG_DUMP", file=sys.stderr)
        return 2
    with open(argv[1], "rb") as f:
        data = f.read()
    info, text = decode(data)
    sys.stderr.write(
        "J3BOOT ramlog: version={version} ring={ring_size} "
        "written={write_pos} restarts={restarts} last_exc={last_exc}\n".format(**info))
    sys.stdout.buffer.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
