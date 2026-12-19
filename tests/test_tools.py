#!/usr/bin/env python3
"""Host-side tests for the image tools and the RAM-log format."""

import io
import os
import struct
import sys
import tarfile
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import check_image  # noqa: E402
import j3log  # noqa: E402
import mkbootimg  # noqa: E402


class BootImageTests(unittest.TestCase):
    def test_header_matches_stock_j320fn(self):
        kernel = bytes(range(256)) * 10  # 2560 bytes -> 2 pages
        img = mkbootimg.build_bootimg(kernel, cmdline="console=ttyS1,115200n8")
        (magic, ksize, kaddr, rsize, raddr, ssize, saddr, taddr, page,
         dtsize, unused, name, cmdline, _) = struct.unpack_from(
            mkbootimg.HEADER_FMT, img, 0)
        self.assertEqual(magic, b"ANDROID!")
        self.assertEqual(ksize, len(kernel))
        # Stock SM-J320FN boot.img (LMY47V) fields:
        self.assertEqual(kaddr, 0x8000)
        self.assertEqual(raddr, 0x1000000)
        self.assertEqual(saddr, 0xF00000)
        self.assertEqual(taddr, 0x100)
        self.assertEqual(page, 2048)
        self.assertEqual(rsize, 0)
        self.assertEqual(ssize, 0)
        self.assertEqual(dtsize, 0)
        self.assertEqual(unused, 0)
        self.assertEqual(cmdline.rstrip(b"\0"), b"console=ttyS1,115200n8")
        self.assertEqual(len(img), 2048 + 4096 + len(b"SEANDROIDENFORCE"))
        self.assertTrue(img.endswith(b"SEANDROIDENFORCE"))

    def test_optional_components_and_no_footer(self):
        img = mkbootimg.build_bootimg(
            b"K" * 100, ramdisk=b"R" * 3000, dt=b"D" * 50,
            seandroid=False, page_size=4096)
        self.assertEqual(len(img), 4096 + 4096 + 4096 + 4096)
        self.assertFalse(img.endswith(b"SEANDROIDENFORCE"))
        self.assertEqual(img[:8], b"ANDROID!")

    def test_odin_tar(self):
        blob = b"ANDROID!" + b"\0" * 100
        tar = mkbootimg.make_odin_tar(blob)
        with tarfile.open(fileobj=io.BytesIO(tar), mode="r:") as tf:
            names = tf.getnames()
            self.assertEqual(names, ["boot.img"])
            self.assertEqual(tf.extractfile("boot.img").read(), blob)

    def test_check_boot_accepts_valid_image(self):
        with tempfile.TemporaryDirectory() as td:
            path = os.path.join(td, "boot.img")
            img = mkbootimg.build_bootimg(b"kernel" * 1000)
            with open(path, "wb") as f:
                f.write(img)
            self.assertEqual(check_image.check_boot(path), 0)

    def test_check_boot_rejects_missing_footer(self):
        with tempfile.TemporaryDirectory() as td:
            path = os.path.join(td, "boot.img")
            img = mkbootimg.build_bootimg(b"kernel", seandroid=False)
            with open(path, "wb") as f:
                f.write(img)
            with self.assertRaises(SystemExit):
                check_image.check_boot(path)


class RamlogTests(unittest.TestCase):
    def make_dump(self, text: bytes, ring_size: int = 1024) -> bytes:
        ring = bytearray(ring_size)
        pos = 0
        for b in text:
            ring[pos % ring_size] = b
            pos += 1
        hdr = struct.pack(j3log.HDR_FMT, j3log.MAGIC, 1, ring_size, pos, 2, 0)
        hdr = hdr + b"\0" * (j3log.HDR_LEN - len(hdr))
        return hdr + bytes(ring)

    def test_decode_wrapped_ring(self):
        text = b"line1\nline2\nline3\n"
        data = self.make_dump(text, ring_size=12)
        info, out = j3log.decode(data)
        self.assertEqual(info["restarts"], 2)
        self.assertEqual(out, text[-12:])

    def test_decode_unwrapped_ring(self):
        text = b"hello j3boot\n"
        data = self.make_dump(text, ring_size=64)
        info, out = j3log.decode(data)
        self.assertEqual(out, text)
        self.assertEqual(info["write_pos"], len(text))

    def test_bad_magic(self):
        with self.assertRaises(ValueError):
            j3log.decode(b"\0" * 128)


if __name__ == "__main__":
    unittest.main()
