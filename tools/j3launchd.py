#!/usr/bin/env python3
"""Manage the minimal iOS 9.3.5 launchd LaunchDaemons whitelist in a mounted rootfs.

Changes are reversible file renames only:
    com.apple.foo.plist -> com.apple.foo.plist.disabled

Usage:
    j3launchd.py status  /path/to/mounted/rootfs
    j3launchd.py apply   /path/to/mounted/rootfs   # keep only the whitelist
    j3launchd.py restore /path/to/mounted/rootfs   # restore all except purplebuddy
    j3launchd.py enable  /path/to/mounted/rootfs NAME...
    j3launchd.py disable /path/to/mounted/rootfs NAME...

NAME is a plist basename (with or without .plist) or a launchd job label.
"""
import os
import plistlib
import sys

LAUNCHD_DIR = "System/Library/LaunchDaemons"

# Minimal graphical boot baseline (Run 79): launchd IPC, SystemConfiguration,
# keybag/security, containers, and the backboardd -> SpringBoard/Lock Screen
# path.  Run 127 adds medialibraryd, which validates/creates MediaLibrary.sqlitedb
# over com.apple.medialibraryd.xpc before SpringBoard/MediaPlayer opens it.
# Everything else -- especially mediaserverd and media/audio daemons --
# stays disabled until the Lock Screen is confirmed stable.
KEEP = {
    "com.apple.SpringBoard.plist",
    "com.apple.backboardd.plist",
    "com.apple.notifyd.plist",
    "com.apple.cfprefsd.xpc.daemon.plist",
    "com.apple.distnoted.xpc.daemon.plist",
    "com.apple.configd.plist",
    "com.apple.lsd.plist",
    "com.apple.mobilegestalt.xpc.plist",
    "com.apple.mobile.keybagd.plist",
    "com.apple.mobile.lockdown.plist",
    "com.apple.securityd.plist",
    "com.apple.medialibraryd.plist",
    "com.apple.containermanagerd.plist",
    "com.apple.mobile.installd.plist",
    "com.apple.assertiond.plist",
    "com.apple.powerd.plist",
    "com.apple.tccd.plist",
    "com.apple.UIKit.pasteboardd.plist",
    "com.apple.TextInput.kbd.plist",
    "com.apple.security.swcagent.plist",
    "com.apple.wifid.plist",            # Run 194: Wi-Fi
    "com.apple.mDNSResponder.plist",    # Run 204: names and connections
    "com.apple.mDNSResponderHelper.plist",
    "com.apple.networkd.plist",
    "com.apple.networkd_privileged.plist",
    "com.apple.SCHelper-embedded.plist",    # Run 205: Settings reads the network settings through it
    "com.apple.geod.plist",                 # map data
    "com.apple.accountsd.plist",            # Safari and Notes ask for accounts
    "com.apple.WebBookmarks.webbookmarksd.plist",
}

# Data files that live in LaunchDaemons but are not launchd jobs.
NON_SERVICE = {
    "com.apple.jetsamproperties.N94.plist",
}

# Disabled before this whitelist work (Setup Assistant must stay out of boot).
PERMANENT_DISABLED = {
    "com.apple.purplebuddy.budd.plist",
}


def ldir(root):
    return os.path.join(root, LAUNCHD_DIR)


def job_label(path):
    try:
        with open(path, "rb") as f:
            return plistlib.load(f).get("Label")
    except Exception:
        return None


def resolve(root, name):
    d = ldir(root)
    if name.endswith(".disabled"):
        return os.path.join(d, name)
    if not name.endswith(".plist"):
        name += ".plist"
    for cand in (name, name + ".disabled"):
        if os.path.exists(os.path.join(d, cand)):
            return os.path.join(d, cand)
    # Fall back to matching the Label field inside the plist.
    for fn in sorted(os.listdir(d)):
        if not fn.endswith((".plist", ".plist.disabled")):
            continue
        p = os.path.join(d, fn)
        if job_label(p) == name:
            return p
    raise SystemExit(f"unknown LaunchDaemon: {name}")


def enable(root, names):
    for n in names:
        p = resolve(root, n)
        if not p.endswith(".disabled"):
            continue
        base = p[:-9]
        parent = os.path.basename(base)
        if parent in PERMANENT_DISABLED:
            print(f"skip permanent disabled {parent}")
            continue
        os.rename(p, base)
        print(f"enable  {parent}")


def disable(root, names):
    for n in names:
        p = resolve(root, n)
        if p.endswith(".disabled"):
            continue
        if os.path.basename(p) in NON_SERVICE:
            raise SystemExit(f"refusing to disable non-service {os.path.basename(p)}")
        os.rename(p, p + ".disabled")
        print(f"disable {os.path.basename(p)}")


def apply(root):
    d = ldir(root)
    changed = 0
    for fn in sorted(os.listdir(d)):
        if not fn.endswith(".plist"):
            continue
        if fn in KEEP or fn in NON_SERVICE:
            continue
        src = os.path.join(d, fn)
        dst = src + ".disabled"
        if os.path.exists(dst):
            # Keep the already-disabled copy; remove the stale active duplicate.
            os.unlink(src)
        else:
            os.rename(src, dst)
        changed += 1
    print(f"applied whitelist: {changed} LaunchDaemon plists disabled, "
          f"{len(KEEP)} kept")


def restore(root):
    d = ldir(root)
    changed = 0
    for fn in sorted(os.listdir(d)):
        if not fn.endswith(".plist.disabled"):
            continue
        orig = fn[:-9]
        if orig in PERMANENT_DISABLED:
            continue
        if os.path.exists(os.path.join(d, orig)):
            os.unlink(os.path.join(d, fn))
        else:
            os.rename(os.path.join(d, fn), os.path.join(d, orig))
        changed += 1
    print(f"restored {changed} LaunchDaemon plists (kept purplebuddy disabled)")


def status(root):
    d = ldir(root)
    enabled = []
    disabled = []
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".plist.disabled"):
            disabled.append(fn)
        elif fn.endswith(".plist"):
            enabled.append(fn)
    print(f"enabled={len(enabled)} disabled={len(disabled)}")
    for fn in enabled:
        print(f"  ON  {fn}")
    print(f"  ... {len(disabled)} disabled")


def main():
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    cmd, root, names = sys.argv[1], sys.argv[2], sys.argv[3:]
    if not os.path.isdir(ldir(root)):
        raise SystemExit(f"not a mounted rootfs (missing {LAUNCHD_DIR}): {root}")
    if cmd == "status":
        status(root)
    elif cmd == "apply":
        apply(root)
    elif cmd == "restore":
        restore(root)
    elif cmd == "enable":
        enable(root, names)
    elif cmd == "disable":
        disable(root, names)
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
