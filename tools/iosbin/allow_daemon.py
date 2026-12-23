#!/usr/bin/env python3
"""Let iOS 9 launchd run an added LaunchDaemon.

launchd refuses any label without ExecuteAllowed in com.apple.jetsamproperties.N94.plist.
Usage: allow_daemon.py <jetsamproperties.plist> <label> <output.plist> [memory limit in MB]
Without a limit iOS kills the daemon when it uses more than 5 MB (SIGKILL, no crash report).
Copy the result over the original with cat, so that the file stays owned by root.
"""
import plistlib
import sys

src, label, out = sys.argv[1:4]
limit = int(sys.argv[4]) if len(sys.argv) > 4 else 0
with open(src, "rb") as f:
    d = plistlib.load(f)
d["Version4"]["Daemon"]["Default"][label] = {"ExecuteAllowed": True, "EnablePressuredExit": False}
if limit:
    d["Version4"]["Daemon"]["Override"][label] = {
        "ActiveSoftMemoryLimit": limit, "InactiveHardMemoryLimit": limit, "JetsamPriority": 14}
with open(out, "wb") as f:
    plistlib.dump(d, f, fmt=plistlib.FMT_BINARY, sort_keys=False)
