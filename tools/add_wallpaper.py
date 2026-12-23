#!/usr/bin/env python3
"""add_wallpaper.py IN OUT: give iPhone4,1 an entry in iOS's /Library/Wallpaper/DefaultWallpapers.plist.

Models not in this list get /Library/Wallpaper/<class>/default, but on screens taller than 480 points iOS adds a suffix
to that name, and the iPhone4,1 files have no such picture: the wallpaper stays black.  A path from the list is used as it is."""
import plistlib
import sys

PATH = "/Library/Wallpaper/iPhone/100.Mars_HERO@2x~iphone.png"


def add(data):
    d = plistlib.loads(data)
    d["iPhone4,1"] = {"default": {"path": PATH, "type": "static"}}
    return plistlib.dumps(d, fmt=plistlib.FMT_BINARY)


if __name__ == "__main__":
    out = add(open(sys.argv[1], "rb").read())
    open(sys.argv[2], "wb").write(out)
