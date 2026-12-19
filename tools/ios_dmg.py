#!/usr/bin/env python3
"""Decrypt an Apple encrcdsa v2 encrypted DMG (iOS root filesystem image).

Usage:
  python3 tools/ios_dmg.py --dmg fw/058-48374-036.dmg \
      --keys fw/keys.json --out fw/rootfs.dmg

The master key is 36 bytes: 16-byte AES-128 key + 20-byte HMAC-SHA1 key.
Each 512-byte block is AES-128-CBC decrypted with IV =
HMAC-SHA1(hmackey, big-endian block_number)[:16] (nlitsme/encrypteddmg
documents the format).  On macOS the AES step uses CommonCrypto through
ctypes; on other systems it needs Python `cryptography`.
"""
import argparse
import ctypes
import hashlib
import json
import os
import struct
import sys

BLOCK = 0x200


class AesCbc:
    def __init__(self, key: bytes):
        self.key = key
        self._lib = None
        try:
            import cryptography  # noqa: F401
        except ImportError:
            self._lib = ctypes.CDLL("/usr/lib/libSystem.B.dylib")
            fn = self._lib.CCCrypt
            fn.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                           ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                           ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                           ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
            fn.restype = ctypes.c_int32
            self._cccrypt = fn
            self._outbuf = ctypes.create_string_buffer(4096)
            self._moved = ctypes.c_size_t(0)
        else:
            from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
            self._Cipher = Cipher
            self._algorithms = algorithms
            self._modes = modes

    def decrypt_block(self, data: bytes, iv: bytes) -> bytes:
        if self._lib is not None:
            inbuf = ctypes.create_string_buffer(data, len(data))
            ivbuf = ctypes.create_string_buffer(iv, 16)
            keybuf = ctypes.create_string_buffer(self.key, len(self.key))
            rc = self._cccrypt(1, 0, 0, keybuf, len(self.key), ivbuf,
                               inbuf, len(data), self._outbuf, len(data),
                               ctypes.byref(self._moved))
            if rc != 0:
                raise RuntimeError(f"CCCrypt failed: {rc}")
            return self._outbuf.raw[:self._moved.value]
        cipher = self._Cipher(self._algorithms.AES(self.key), self._modes.CBC(iv))
        d = cipher.decryptor()
        return d.update(data) + d.finalize()


def decrypt_dmg(dmg_path: str, out_path: str, master_key_hex: str) -> int:
    master = bytes.fromhex(master_key_hex)
    if len(master) < 36:
        raise ValueError(f"master key is {len(master)} bytes, expected 36")
    with open(dmg_path, "rb") as f:
        hdr = f.read(0x4c)
        (sig, version, block_iv_len, block_mode, block_alg, key_bits,
         iv_alg, iv_bits, _guid, bpb, data_len, data_off,
         nritems) = struct.unpack(">8s7L16sLQQL", hdr)
        if sig != b"encrcdsa" or version != 2:
            raise ValueError("not an encrcdsa v2 DMG")
        if bpb != BLOCK or key_bits != 128 or block_iv_len != 16:
            raise ValueError("unsupported DMG geometry")
        aeskey = master[:16]
        hmackey = master[16:36]
        if hmackey and len(hmackey) != 20:
            raise ValueError("bad HMAC key length")
        aes = AesCbc(aeskey)
        nrblocks = (data_len + BLOCK - 1) // BLOCK

        ipad = bytes(b ^ 0x36 for b in hmackey) + b"\x36" * (64 - len(hmackey))
        opad = bytes(b ^ 0x5c for b in hmackey) + b"\x5c" * (64 - len(hmackey))
        inner_base = hashlib.sha1(ipad)
        outer_base = hashlib.sha1(opad)

        f.seek(data_off)
        tmp = os.path.join(os.path.dirname(out_path) or ".",
                           os.path.basename(out_path) + ".tmp")
        written = 0
        chunk_blocks = 8192
        with open(tmp, "wb") as out:
            for n0 in range(0, nrblocks, chunk_blocks):
                nb = min(chunk_blocks, nrblocks - n0)
                data = f.read(nb * BLOCK)
                if len(data) < nb * BLOCK and n0 + nb < nrblocks:
                    raise IOError("short read from DMG")
                buf = bytearray()
                for i in range(nb):
                    n = n0 + i
                    off = i * BLOCK
                    blk = data[off:off + BLOCK]
                    if len(blk) != BLOCK:
                        # final partial block is still encrypted as a full
                        # block in the file; only output data_len bytes.
                        data_full = f.read(0)
                        raise IOError("truncated final DMG block")
                    h = inner_base.copy()
                    h.update(struct.pack(">L", n))
                    iv = outer_base.copy()
                    iv.update(h.digest())
                    ivb = iv.digest()[:16]
                    dec = aes.decrypt_block(blk, ivb)
                    if n == nrblocks - 1:
                        tail = data_len - n * BLOCK
                        dec = dec[:tail]
                    buf += dec
                    written += len(dec)
                out.write(buf)
        os.replace(tmp, out_path)
    return written


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dmg", required=True)
    ap.add_argument("--keys", default="fw/keys.json")
    ap.add_argument("--key-name", default="058-48374-036.dmg")
    ap.add_argument("--key", help="override 36-byte master key hex")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    key = args.key
    if not key:
        with open(args.keys) as f:
            key = json.load(f)[args.key_name]["master_key"]
    n = decrypt_dmg(args.dmg, args.out, key)
    print(f"wrote {args.out}: {n} bytes sha256="
          f"{hashlib.sha256(open(args.out, 'rb').read()).hexdigest()[:16]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
