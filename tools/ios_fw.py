#!/usr/bin/env python3
"""Extract/decrypt the user's own iPhone4,1 iOS 9.3.5 (13G36) boot files.

Reads keys/IVs from a local JSON file (default fw/keys.json, gitignored) so
no Apple keys or binaries live in the repository.  Works directly on the
IPSW (zip) or an already extracted fw/ directory.

Outputs in --outdir:
  kernelcache.n94.macho   raw 32-bit ARM Mach-O (LZSS unpacked)
  DeviceTree.n94ap.bin    decrypted device tree
  restore_ramdisk.dmg     decrypted restore ramdisk image (raw DMG)
"""
import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
import zipfile
import zlib

DT_PATH = "Firmware/all_flash/all_flash.n94ap.production/DeviceTree.n94ap.img3"
RAMDISK = "058-49032-036.dmg"
OUT = {
    "kernelcache.release.n94": "kernelcache.n94.macho",
    DT_PATH: "DeviceTree.n94ap.bin",
    RAMDISK: "restore_ramdisk.dmg",
}


def aes_cbc_decrypt(data: bytes, key_hex: str, iv_hex: str) -> bytes:
    key = bytes.fromhex(key_hex)
    iv = bytes.fromhex(iv_hex)
    if len(key) not in (16, 24, 32) or len(iv) != 16:
        raise ValueError("bad AES key/iv length")
    try:
        from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
        d = Cipher(algorithms.AES(key), modes.CBC(iv)).decryptor()
        return d.update(data) + d.finalize()
    except ImportError:
        cipher = {16: "aes-128-cbc", 24: "aes-192-cbc",
                  32: "aes-256-cbc"}[len(key)]
        p = subprocess.run(
            ["openssl", "enc", "-" + cipher, "-d", "-nopad",
             "-K", key.hex(), "-iv", iv.hex()],
            input=data, stdout=subprocess.PIPE, check=True)
        return p.stdout


def img3_data(blob: bytes, iv: str, key: str) -> bytes:
    if blob[:4] != b"3gmI":
        raise ValueError("not an IMG3 file")
    off = 20
    while off < len(blob):
        magic, total, dlen = struct.unpack_from("<4sII", blob, off)
        if magic == b"ATAD":
            padded = (dlen + 15) & ~15
            if 12 + padded > total:
                raise ValueError("DATA tag shorter than padded payload")
            data = blob[off + 12: off + 12 + padded]
            return aes_cbc_decrypt(data, key, iv)[:dlen]
        off += total
    raise ValueError("no DATA tag")


def lzss_decode(src: bytes, out_len: int) -> bytes:
    """Apple/Okumura LZSS: N=4096, F=18, THRESHOLD=2 (m0xnu fw.py)."""
    N, F = 4096, 18
    ring = bytearray(b" " * N)
    r, out, i, flags = N - F, bytearray(), 0, 0
    while i < len(src) and len(out) < out_len:
        flags >>= 1
        if not flags & 0x100:
            flags = src[i] | 0xFF00
            i += 1
            if i >= len(src):
                break
        if flags & 1:
            c = src[i]
            i += 1
            out.append(c)
            ring[r] = c
            r = (r + 1) & (N - 1)
        else:
            if i + 1 >= len(src):
                break
            a, b = src[i], src[i + 1]
            i += 2
            pos, ln = a | ((b & 0xF0) << 4), (b & 0x0F) + 3
            for k in range(ln):
                c = ring[(pos + k) & (N - 1)]
                out.append(c)
                ring[r] = c
                r = (r + 1) & (N - 1)
    return bytes(out[:out_len])


def unpack_kernel(data: bytes) -> bytes:
    if data[:8] != b"complzss":
        raise ValueError(f"kernelcache is not complzss: {data[:8]!r}")
    csum, ulen, clen = struct.unpack_from(">III", data, 8)
    macho = lzss_decode(data[0x180:0x180 + clen], ulen)
    if len(macho) != ulen:
        raise ValueError("short LZSS output")
    if zlib.adler32(macho) != csum:
        raise ValueError("LZSS checksum mismatch")
    magic, cputype = struct.unpack_from("<II", macho, 0)
    if magic != 0xFEEDFACE or cputype != 12:
        raise ValueError("not a 32-bit ARM Mach-O")
    return macho


def read_entry(ipsw: str, fwdir: str, name: str) -> bytes:
    local = os.path.join(fwdir, name)
    if os.path.exists(local):
        with open(local, "rb") as f:
            return f.read()
    if not ipsw or not os.path.exists(ipsw):
        raise FileNotFoundError(f"{name} not in fw/ and no IPSW given")
    with zipfile.ZipFile(ipsw) as z:
        return z.read(name)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ipsw", default="",
                    help="iPhone4,1_9.3.5_13G36_Restore.ipsw")
    ap.add_argument("--fwdir", default="fw")
    ap.add_argument("--keys", default="fw/keys.json")
    ap.add_argument("--outdir", default="fw")
    args = ap.parse_args()

    with open(args.keys) as f:
        keys = json.load(f)
    os.makedirs(args.outdir, exist_ok=True)
    for name, outname in OUT.items():
        out = os.path.join(args.outdir, outname)
        if os.path.exists(out):
            print(f"skip {out}")
            continue
        blob = read_entry(args.ipsw, args.fwdir, name)
        k = keys[name]
        data = img3_data(blob, k["iv"], k["key"])
        if name.startswith("kernelcache"):
            data = unpack_kernel(data)
        with open(out, "wb") as f:
            f.write(data)
        print(f"{out}: {len(data)} bytes sha256={hashlib.sha256(data).hexdigest()[:16]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
