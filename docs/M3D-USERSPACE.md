# M3d — iOS userspace bring-up (launchd → SpringBoard)

> **Historical:** notes from Runs 26 to 33. Current state: [`MILESTONES.md`](MILESTONES.md) and [`BRINGUP-LOG.md`](BRINGUP-LOG.md).

## Run 26 result: launchd reached

Run 26 booted all the way through XNU init and rootfs mount:

* `BSD root: md0, major 2, minor 0`
* eMMC driver ready (`CID 'QN16BB'`, 15,269,888 sectors)
* HFSX root mounted read-only from GPT `SYSTEM`
* `/sbin/launchd` ran from the iOS 9.3.5 rootfs for ~2 minutes and logged
  kext/daemon bootstrap messages to the panel console

The first userspace blocker is expected: iOS launchd has a built-in
restore-environment boot task (`restore-datapartition`) with
`RequireSuccess` whose program is `/usr/libexec/HorizonSetup`.  Stock iOS
9.3.5 rootfs does not ship that file, so launchd's early boot fails.

## Run 27 changes

1. **`tools/iosbin/horizon.c`** — userspace helper installed as
   `/usr/libexec/HorizonSetup`, adapted from the m0xnu helper:
   - mounts `/private/var` from fstab (our rootfs fstab now points at
     `/dev/md1`, `/dev/md0`),
   - creates iOS 9 container/mobile directories on the writable var volume,
   - writes `disabled.plist`, migration/Setup preferences, activation
     state, timezone/ICU symlinks and console markers
     (`[J3] HorizonSetup starting/mount status/done`).

2. **Ad-hoc signing + AMFI trust cache**:
   - `tools/iosbin/build.sh` builds `out/iosbin/HorizonSetup` with Apple
     clang/ld64 (`-arch armv7 -ios_version_min 9.0`) against stub dylibs,
     then ad-hoc signs it with `tools/codesign.py`;
   - `tools/mkxnu_j3.py --trust-cache out/iosbin/HorizonSetup.cdhash`
     embeds an AMFI `loaded_trust_caches` node after the shim data and
     points `exy_tc_head` at it (`AMFI_TC_INIT_SITE` hook already exists).

3. **Rootfs working image** `out/rootfs-j3.hfsx` (from the user's stock
   `fw/rootfs.hfsx`, HFSX, 2,113,417,216 B):
   - `/usr/libexec/HorizonSetup` installed mode 0755;
   - `/private/etc/fstab` updated to:
     ```text
     /dev/md0 / hfs ro 0 1
     /dev/md1 /private/var hfs rw,nosuid,nodev 0 2
     ```

## Flash/test

```bash
# 2.1 GB rootfs: stream via adb exec-in (TWRP adbd rejects non-PTY adb shell)
adb exec-in "dd of=/dev/block/platform/sdio_emmc/by-name/SYSTEM bs=4096" < out/rootfs-j3.hfsx
adb shell sync
adb push out/xnu-boot.img /tmp/xnu-boot.img
adb shell "dd if=/tmp/xnu-boot.img of=/dev/block/platform/sdio_emmc/by-name/KERNEL bs=4096"
adb shell sync
adb reboot
```

`userdata` (`out/var.img`) is already flashed and verified; no need to
rewrite it.  Expected new logs: `[J3] HorizonSetup starting`,
`[J3] HorizonSetup mount status=0x0`, `[J3] HorizonSetup done`, followed
by launchd continuing system boot.  Then next blockers can be addressed
(AKS/keybagd, display/backboardd, touch).

## Run 28/29: mount /dev/md1 direct

Run 27/28 showed HorizonSetup running and `mount_hfs` stopping inside
`mount()` for `/private/var` (no md1 strategy breadcrumbs). fstab root
entry `/dev/md0 /` may have caused `mount -a` to attempt a root remount
first. Run 29:
- HorizonSetup directly execs `mount -v -t hfs /dev/md1 /private/var`;
- md1 strategy entry marker `[j3xnu] S<n> min=1 cnt=... fl=... blk=...`;
- `tools/j3flash_diff.py` writes only changed 4 KiB blocks to SYSTEM.

## Run 33: pre-seeded HFS private directories

Run 32 confirmed md1 strategy fully returns (including correct 32 KiB
bitmap data and `buf_biodone`).  The RW mount stall is after bitmap scan,
likely `hfs_privatedir_init` creating the private hardlink dirs while
waiting for the scan thread's bitmap lock.  `out/var2.img` is
`out/var.img` with both HFS private directories pre-created (via a macOS
HFS+ hardlink, then removing test files); only 4 blocks changed and
were sparse-flashed to `userdata`.
