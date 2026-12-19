#!/usr/bin/env python3
"""Sanity checks for the j3boot ELF/binary and the generated boot.img."""

import struct
import sys

EXPECTED_ENTRY = 0x80008000
MAX_BOOT_PARTITION = 20 * 1024 * 1024   # BOARD_BOOTIMAGE_PARTITION_SIZE
PRACTICAL_LIMIT = 16 * 1024 * 1024      # xnu-j3 reports the bootloader limit
SEANDROID = b"SEANDROIDENFORCE"
HEADER_FMT = "<8s10I16s512s32s"


def check_elf(path: str) -> int:
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise SystemExit(f"{path}: not a little-endian ELF32 file")
    (e_type, e_machine, e_version, e_entry, e_phoff, e_shoff, e_flags,
     e_ehsize, e_phentsize, e_phnum) = struct.unpack_from("<HHIIIIIHHH", data, 16)
    if e_machine != 40:
        raise SystemExit(f"{path}: e_machine={e_machine}, expected ARM (40)")
    if e_entry != EXPECTED_ENTRY:
        raise SystemExit(f"{path}: entry 0x{e_entry:x} != 0x{EXPECTED_ENTRY:x}")
    lo, hi = None, None
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = \
            struct.unpack_from("<IIIIIIII", data, off)
        if p_type != 1:  # PT_LOAD
            continue
        if p_paddr < 0x80000000 or p_paddr > 0xDFFFFFFF:
            raise SystemExit(f"{path}: PT_LOAD at bad physical 0x{p_paddr:x}")
        lo = p_paddr if lo is None else min(lo, p_paddr)
        hi = max(hi or 0, p_paddr + p_memsz)
    if lo != EXPECTED_ENTRY:
        raise SystemExit(f"{path}: first PT_LOAD 0x{lo:x} != 0x{EXPECTED_ENTRY:x}")
    span = hi - lo
    if span > PRACTICAL_LIMIT:
        raise SystemExit(f"{path}: image span {span} bytes exceeds 16 MiB")
    print(f"check_image: ELF ok entry=0x{e_entry:x} span={span} bytes")
    return 0


def check_boot(path: str) -> int:
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 608:
        raise SystemExit(f"{path}: too small")
    (magic, ksize, kaddr, rsize, raddr, ssize, saddr, taddr, page,
     dtsize, _unused, _name, _cmd, _id) = struct.unpack_from(HEADER_FMT, data, 0)
    if magic != b"ANDROID!":
        raise SystemExit(f"{path}: bad magic {magic!r}")
    if page not in (2048, 4096, 8192):
        raise SystemExit(f"{path}: bad page size {page}")
    if kaddr != 0x8000:
        raise SystemExit(f"{path}: kernel_addr 0x{kaddr:x} != stock 0x8000")
    if taddr != 0x100:
        raise SystemExit(f"{path}: tags_addr 0x{taddr:x} != stock 0x100")

    def padded(n):
        return ((n + page - 1) // page) * page

    expected = page + padded(ksize) + padded(rsize) + padded(ssize) + padded(dtsize)
    if data[-len(SEANDROID):] != SEANDROID:
        raise SystemExit(f"{path}: missing SEANDROIDENFORCE footer")
    if len(data) != expected + len(SEANDROID):
        raise SystemExit(f"{path}: size {len(data)} != expected {expected + len(SEANDROID)}")
    if len(data) > MAX_BOOT_PARTITION:
        raise SystemExit(f"{path}: exceeds 20 MiB boot partition")
    print(f"check_image: boot.img ok size={len(data)} kernel={ksize} bytes")
    return 0


def main(argv):
    if len(argv) != 3:
        raise SystemExit("usage: check_image.py elf|boot PATH")
    kind, path = argv[1], argv[2]
    if kind == "elf":
        return check_elf(path)
    if kind == "boot":
        return check_boot(path)
    raise SystemExit("unknown check")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
