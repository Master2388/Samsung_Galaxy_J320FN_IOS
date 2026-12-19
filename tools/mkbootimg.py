#!/usr/bin/env python3
"""Build a Samsung/Spreadtrum J320FN (j3xnlte) Android boot.img.

Layout matches the stock SM-J320FN boot image (Android 5.1.1 LMY47V):

  * boot image header, page size 2048, magic "ANDROID!"
  * header v0 fields: kernel_size/addr, ramdisk_size/addr, second_size/addr,
    tags_addr, page_size, dt_size, unused
  * kernel, optional ramdisk, optional second, optional dt, page aligned
  * "SEANDROIDENFORCE" footer appended (as in the j3xnlte device tree's
    bootimg.mk; required for the stock Samsung bootloader)

Addresses in the header are offsets from base 0, exactly like the stock
image (kernel_addr=0x8000, ramdisk_addr=0x1000000, tags_addr=0x100,
second_addr=0xf00000); the Spreadtrum bootloader adds the 0x80000000 DRAM
base when loading.  The kernel payload itself is linked at 0x80008000.

The optional Odin package is a plain ustar tar containing boot.img, which
is what Odin/Heimdall expect in AP.
"""

import argparse
import io
import struct
import sys
import tarfile

MAGIC = b"ANDROID!"
HEADER_FMT = "<8s10I16s512s32s"
HEADER_SIZE = struct.calcsize(HEADER_FMT)
SEANDROID = b"SEANDROIDENFORCE"


def pad(data: bytes, page: int) -> bytes:
    rem = len(data) % page
    return data if rem == 0 else data + b"\x00" * (page - rem)


def build_bootimg(kernel: bytes, ramdisk: bytes = b"", second: bytes = b"",
                  dt: bytes = b"", base: int = 0, kernel_offset: int = 0x8000,
                  ramdisk_offset: int = 0x1000000, second_offset: int = 0xF00000,
                  tags_offset: int = 0x100, page_size: int = 2048,
                  cmdline: str = "", board: str = "",
                  seandroid: bool = True) -> bytes:
    if page_size not in (2048, 4096, 8192):
        raise ValueError("unsupported page size")
    cmd = cmdline.encode("ascii")
    if len(cmd) >= 512:
        raise ValueError("cmdline too long")
    name = board.encode("ascii")
    if len(name) > 16:
        raise ValueError("board name longer than 16 bytes")

    header = struct.pack(
        HEADER_FMT,
        MAGIC,
        len(kernel),
        base + kernel_offset,
        len(ramdisk),
        base + ramdisk_offset,
        len(second),
        base + second_offset,
        base + tags_offset,
        page_size,
        len(dt),
        0,  # unused / header_version in later formats
        name,
        cmd,
        b"\x00" * 32,
    )
    header = header + b"\x00" * (page_size - len(header))

    out = bytearray(header)
    out += pad(kernel, page_size)
    if ramdisk:
        out += pad(ramdisk, page_size)
    if second:
        out += pad(second, page_size)
    if dt:
        out += pad(dt, page_size)
    if seandroid:
        out += SEANDROID
    return bytes(out)


def make_odin_tar(boot_img: bytes, name: str = "boot.img") -> bytes:
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
        info = tarfile.TarInfo(name)
        info.size = len(boot_img)
        info.mode = 0o644
        info.mtime = 0
        tf.addfile(info, io.BytesIO(boot_img))
    return buf.getvalue()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--kernel", required=True, help="raw kernel payload binary")
    ap.add_argument("--output", required=True, help="output boot.img path")
    ap.add_argument("--ramdisk", help="optional ramdisk file")
    ap.add_argument("--second", help="optional second stage file")
    ap.add_argument("--dt", help="optional appended dt image")
    ap.add_argument("--base", type=lambda x: int(x, 0), default=0)
    ap.add_argument("--kernel-offset", type=lambda x: int(x, 0), default=0x8000)
    ap.add_argument("--ramdisk-offset", type=lambda x: int(x, 0), default=0x1000000)
    ap.add_argument("--second-offset", type=lambda x: int(x, 0), default=0xF00000)
    ap.add_argument("--tags-offset", type=lambda x: int(x, 0), default=0x100)
    ap.add_argument("--pagesize", type=int, default=2048)
    ap.add_argument("--cmdline", default="")
    ap.add_argument("--board", default="")
    ap.add_argument("--no-seandroid", action="store_true",
                    help="omit the SEANDROIDENFORCE footer")
    ap.add_argument("--odin-tar", help="also write an Odin ustar tar")
    args = ap.parse_args()

    def read(path):
        if not path:
            return b""
        with open(path, "rb") as f:
            return f.read()

    img = build_bootimg(
        kernel=read(args.kernel),
        ramdisk=read(args.ramdisk),
        second=read(args.second),
        dt=read(args.dt),
        base=args.base,
        kernel_offset=args.kernel_offset,
        ramdisk_offset=args.ramdisk_offset,
        second_offset=args.second_offset,
        tags_offset=args.tags_offset,
        page_size=args.pagesize,
        cmdline=args.cmdline,
        board=args.board,
        seandroid=not args.no_seandroid,
    )
    with open(args.output, "wb") as f:
        f.write(img)
    if args.odin_tar:
        with open(args.odin_tar, "wb") as f:
            f.write(make_odin_tar(img))
    print(f"wrote {args.output}: {len(img)} bytes, page={args.pagesize}, "
          f"kernel_addr=0x{args.base + args.kernel_offset:x}, "
          f"footer={'SEANDROIDENFORCE' if not args.no_seandroid else 'none'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
