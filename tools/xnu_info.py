#!/usr/bin/env python3
"""Inspect a 32-bit ARM prelinked XNU kernelcache (Mach-O).

Usage: python3 tools/xnu_info.py fw/kernelcache.n94.macho [--kexts] [--sym NAME]
Prints segments, entry point, UUID, symbol counts, prelinked kexts and
addresses of selected strings/symbols useful for the SC9830 shim.
"""
import argparse
import plistlib
import re
import struct
import sys

MH_MAGIC = 0xFEEDFACE


def parse_macho(m: bytes):
    magic, cputype, _sub, _filetype, ncmds, _sz, _flags = struct.unpack_from("<7I", m, 0)
    if magic != MH_MAGIC or cputype != 12:
        raise ValueError("not a 32-bit ARM Mach-O")
    off = 28
    segs, sections, entry, uuid, symtab, dysym = [], [], None, None, None, None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", m, off)
        if cmd == 1:  # LC_SEGMENT
            name = m[off + 8:off + 24].rstrip(b"\0").decode()
            va, vs, fo, fs = struct.unpack_from("<IIII", m, off + 24)
            nsects = struct.unpack_from("<I", m, off + 48)[0]
            segs.append((name, va, vs, fo, fs))
            so = off + 56
            for _s in range(nsects):
                sn = m[so:so + 16].rstrip(b"\0").decode()
                addr, ssize, soff = struct.unpack_from("<III", m, so + 32)
                sections.append((name, sn, addr, ssize, soff))
                so += 68
        elif cmd == 5:  # LC_UNIXTHREAD
            entry = struct.unpack_from("<I", m, off + 16 + 15 * 4)[0]
        elif cmd == 0x1B:  # LC_UUID
            uuid = m[off + 8:off + 24].hex()
        elif cmd == 2:  # LC_SYMTAB
            symoff, nsyms, stroff, strsize = struct.unpack_from("<IIII", m, off + 8)
            symtab = (symoff, nsyms, stroff, strsize)
        elif cmd == 0xB:  # LC_DYSYMTAB
            dysym = struct.unpack_from("<18I", m, off + 8)
        off += size
    return segs, sections, entry, uuid, symtab, dysym


def va_to_off(segs, va):
    for name, sva, svs, fo, fs in segs:
        if sva <= va < sva + fs:
            return fo + (va - sva)
    return None


def off_to_va(segs, off):
    for name, sva, svs, fo, fs in segs:
        if fo <= off < fo + fs:
            return sva + (off - fo)
    return None


def parse_symtab(m, symtab):
    if not symtab:
        return {}
    symoff, nsyms, stroff, strsize = symtab
    out = {}
    for i in range(nsyms):
        n_strx, n_type, n_sect, n_desc, n_value = struct.unpack_from(
            "<IBBHI", m, symoff + i * 12)
        if n_strx >= strsize:
            continue
        end = m.find(b"\0", stroff + n_strx, stroff + strsize)
        name = m[stroff + n_strx:end].decode(errors="replace")
        out.setdefault(name, n_value)
    return out


def parse_prelink_info(m, segs):
    for name, sva, svs, fo, fs in segs:
        if name == "__PRELINK_INFO":
            blob = m[fo:fo + fs]
            s = blob.find(b"<dict>")
            e = blob.rfind(b"</dict>")
            if s < 0 or e < 0:
                return []
            xml = b'<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0">' + \
                  blob[s:e + 7] + b"</plist>"
            try:
                d = plistlib.loads(xml)
            except Exception:
                return []
            return d.get("_PrelinkInfoDictionary", [])
    return []


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("kernelcache")
    ap.add_argument("--kexts", action="store_true")
    ap.add_argument("--sym", action="append", default=[])
    ap.add_argument("--find", action="append", default=[])
    args = ap.parse_args()
    m = open(args.kernelcache, "rb").read()
    segs, sections, entry, uuid, symtab, dysym = parse_macho(m)
    print(f"size={len(m)} entry=0x{entry:08x} uuid={uuid}")
    print("segments:")
    for name, va, vs, fo, fs in segs:
        print(f"  {name:<15} vm=0x{va:08x} vmsize=0x{vs:08x} "
              f"fileoff=0x{fo:08x} filesize=0x{fs:08x}")
    print("sections:")
    for seg, sn, addr, size, soff in sections:
        print(f"  {seg:<15} {sn:<20} addr=0x{addr:08x} size=0x{size:x}")
    if symtab:
        syms = parse_symtab(m, symtab)
        print(f"symbols={len(syms)}")
        for name in args.sym:
            for cand in (name, "_" + name):
                if cand in syms:
                    print(f"  sym {cand} = 0x{syms[cand]:08x}")
                    break
            else:
                print(f"  sym {name} = <not found>")
    for needle in args.find:
        b = needle.encode()
        idx = 0
        hits = 0
        while True:
            idx = m.find(b, idx)
            if idx < 0:
                break
            va = off_to_va(segs, idx)
            print(f"  str {needle!r}: file=0x{idx:x} va=0x{va:08x}" if va else
                  f"  str {needle!r}: file=0x{idx:x} va=?")
            idx += len(b)
            hits += 1
            if hits >= 8:
                break
    k = parse_prelink_info(m, segs)
    print(f"prelinked kexts={len(k)}")
    if args.kexts:
        for d in k:
            ident = d.get("CFBundleIdentifier", "?")
            la = d.get("_PrelinkExecutableLoadAddr", 0)
            sz = d.get("_PrelinkExecutableSize", 0)
            if isinstance(la, int):
                print(f"  {ident:<55} load=0x{la:08x} size=0x{sz:x}")
            else:
                print(f"  {ident:<55} load={la}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
