#!/usr/bin/env python3
"""Let iOS 9 launchd run an added LaunchDaemon.

launchd refuses any label without ExecuteAllowed in com.apple.jetsamproperties.N94.plist.
Usage: allow_daemon.py <jetsamproperties.plist> <label> <output.plist>
Copy the result over the original with cat, so that the file stays owned by root.
"""
import plistlib
import sys

src, label, out = sys.argv[1:4]
with open(src, "rb") as f:
    d = plistlib.load(f)
d["Version4"]["Daemon"]["Default"][label] = {"ExecuteAllowed": True, "EnablePressuredExit": False}
with open(out, "wb") as f:
    plistlib.dump(d, f, fmt=plistlib.FMT_BINARY, sort_keys=False)
