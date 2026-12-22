#!/usr/bin/env python3
"""Temporarily add LC_LOAD_DYLIB /usr/lib/libj3probe.dylib to SpringBoard.

Preserves the original SpringBoard entitlements and ad-hoc signs the result
with tools/codesign.py so launchd/dyld can load the probe dylib without
relying on DYLD_INSERT_LIBRARIES environment passing.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import codesign  # noqa: E402

LC_LOAD_DYLIB = 0x0C
LC_CODE_SIGNATURE = 0x1D
CSMAGIC_ENTITLEMENTS = 0xFADE7171


def extract_entitlements(data):
    ncmds, sizeofcmds, first_sect_off, linkedit, cs = codesign._find_commands(data)
    if not cs:
        raise SystemExit("SpringBoard has no LC_CODE_SIGNATURE")
    cs_off, cs_size = cs[1], cs[2]
    sb = data[cs_off:cs_off + cs_size]
    magic, length, count = struct.unpack_from(">III", sb, 0)
    if magic != 0xFADE0CC0:
        raise SystemExit("bad embedded signature superblob")
    for i in range(count):
        slot, off = struct.unpack_from(">II", sb, 12 + i * 8)
        bm, bl = struct.unpack_from(">II", sb, off)
        if slot == 5 and bm == CSMAGIC_ENTITLEMENTS:
            return sb[off + 8:off + bl]
    return b""


def patch(data, dylib_path, ident="com.apple.springboard"):
    path_b = dylib_path.encode() + b"\0"
    cmdsize = (24 + len(path_b) + 3) & ~3
    new_cmd = struct.pack("<IIIIII", LC_LOAD_DYLIB, cmdsize, 24, 2, 0, 0)
    new_cmd += path_b + b"\0" * (cmdsize - 24 - len(path_b))

    magic, cputype, cpusub, filetype, ncmds, sizeofcmds, flags = struct.unpack_from("<7I", data, 0)
    if magic != 0xFEEDFACE:
        raise SystemExit("not a 32-bit Mach-O")
    if filetype != 2:
        raise SystemExit("not an MH_EXECUTE")
    first_sect_off = codesign._find_commands(data)[2]
    if 28 + sizeofcmds + cmdsize > first_sect_off:
        raise SystemExit("no header padding for LC_LOAD_DYLIB")

    old_cmds = data[28:28 + sizeofcmds]
    out = bytearray()
    off = 0
    inserted = False
    while off < len(old_cmds):
        cmd, size = struct.unpack_from("<II", old_cmds, off)
        if size < 8 or off + size > len(old_cmds):
            raise SystemExit("corrupt load command table")
        if cmd == LC_LOAD_DYLIB:
            name_off = struct.unpack_from("<I", old_cmds, off + 8)[0]
            name = old_cmds[off + name_off:off + size].split(b"\0", 1)[0]
            if name == path_b[:-1]:
                raise SystemExit(f"{dylib_path} already in load commands")
        if cmd == LC_CODE_SIGNATURE and not inserted:
            out += new_cmd
            inserted = True
        out += old_cmds[off:off + size]
        off += size
    if not inserted:
        out += new_cmd

    buf = bytearray(data)
    struct.pack_into("<II", buf, 16, ncmds + 1, sizeofcmds + len(new_cmd))
    buf[28:28 + len(out)] = out

    ent = extract_entitlements(data)
    signed, cdhash = codesign.sign_macho(bytes(buf), ident, ent)
    return signed, cdhash, ent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("springboard")
    ap.add_argument("-o", "--output", help="output path (default: overwrite input in place)")
    ap.add_argument("--dylib", default="/usr/lib/libj3probe.dylib")
    ap.add_argument("--ident", default="com.apple.springboard",
                    help="code signing identifier (com.apple.purplebuddy for Setup)")
    a = ap.parse_args()
    data = open(a.springboard, "rb").read()
    out, cdhash, ent = patch(data, a.dylib, a.ident)
    dst = a.output or a.springboard
    if a.output:
        with open(dst, "wb") as f:
            f.write(out)
    else:
        with open(dst, "r+b") as f:
            f.seek(0)
            f.write(out)
            f.truncate()
    print(f"patched {dst}: {len(out)} bytes, entitlements {len(ent)} bytes, cdhash {cdhash.hex()}")


if __name__ == "__main__":
    main()
