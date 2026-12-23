"""/private/var: enlarging the volume and copying only its used blocks."""
import io
import os
import stat
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import hfs_grow  # noqa: E402
import pull_var  # noqa: E402

BS = 4096


def volume(blocks=40000, used=(0, 1, 2, 3, 9, 10, 500)):
    """A minimal volume: bitmap in blocks 1 and 2, headers at both ends."""
    img = bytearray(blocks * BS)
    bm = bytearray(2 * BS)
    for i in used + (blocks - 1,):
        bm[i >> 3] |= 0x80 >> (i & 7)
        img[i * BS:i * BS + 4] = struct.pack(">I", i)
    img[BS:3 * BS] = bm
    h = bytearray(512)
    struct.pack_into(">2sHI", h, 0, b"H+", 4, 0x80000100)
    struct.pack_into(">3I", h, 40, BS, blocks, blocks - len(used) - 1)
    struct.pack_into(">QII2I", h, 112, 2 * BS, BS, 2, 1, 2)
    img[1024:1536] = h
    img[-1024:-512] = h
    return img


class Var(unittest.TestCase):
    def test_grow(self):
        img = volume()
        new = 1283072
        runs = hfs_grow.grow(io.BytesIO(img), new)
        self.assertEqual([(s, len(d) // BS) for s, d in runs], [(11, 40), (new - 1, 1), (0, 1)])
        bm, head = runs[0][1], runs[2][1][1024:1536]
        self.assertEqual({i for i in range(new) if bm[i >> 3] >> (7 - (i & 7)) & 1},
                         {0, 3, 9, 10, 500, new - 1} | set(range(11, 51)))
        self.assertEqual(struct.unpack_from(">2I", head, 44), (new, new - 46))
        self.assertEqual(head, runs[1][1][BS - 1024:BS - 512])
        self.assertEqual(runs[2][1][:1024], bytes(img[:1024]))

    def test_grow_refuses(self):
        img = volume()
        img[BS] ^= 0x08                 # bitmap no longer matches the free count
        self.assertRaises(SystemExit, hfs_grow.grow, io.BytesIO(img), 50000)
        self.assertRaises(SystemExit, hfs_grow.grow, io.BytesIO(volume()), 40000)

    def test_pull(self):
        with tempfile.TemporaryDirectory() as t:
            img = volume()
            with open(t + "/userdata", "wb") as f:
                f.write(img + b"\xff" * BS * 8)
            with open(t + "/adb", "w") as f:
                f.write('#!/bin/sh\nif [ "$1" = get-state ]; then echo recovery; else eval "$2"; fi\n')
            with open(t + "/blk", "w") as f:        # stands in for tools/j3blk.c
                f.write('#!/bin/sh\nshift; d=$1; shift\nwhile [ $# -gt 0 ]; do dd if=$d bs=4096 skip=$1 count=$2 '
                        '2>/dev/null; shift 2; done\n')
            os.chmod(t + "/blk", stat.S_IRWXU)
            os.chmod(t + "/adb", stat.S_IRWXU)
            code = ("import sys;sys.path.insert(0,%r);import pull_var as p;p.DEV=%r;p.BLK=%r;p.push_tool=lambda:0;p.pull('9');"
                    "p.unpack('var9.runs.gz','out.img')" % (ROOT + "/tools", t + "/userdata", t + "/blk"))
            subprocess.run([sys.executable, "-c", code], cwd=t, check=True, stdout=subprocess.DEVNULL,
                           env={**os.environ, "PATH": t + ":" + os.environ["PATH"]})
            with open(t + "/out.img", "rb") as f:
                self.assertEqual(f.read(), bytes(img))

    def test_wallpaper(self):
        import plistlib
        import add_wallpaper
        old = {"iPhone5,3": {"x": {"default": {"path": "/a.png", "type": "static"}}}}
        new = plistlib.loads(add_wallpaper.add(plistlib.dumps(old)))
        self.assertEqual(new.pop("iPhone4,1"), {"default": {"path": add_wallpaper.PATH, "type": "static"}})
        self.assertEqual(new, old)


if __name__ == "__main__":
    unittest.main()
