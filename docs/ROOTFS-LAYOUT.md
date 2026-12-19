# Internal-eMMC rootfs layout (no microSD)

The target SM-J320FN has a damaged microSD slot and no UART. All iOS 9
storage therefore lives in the internal eMMC partitions whose exact raw
LBAs were read on the device by `j3boot` M2 (see `docs/HARDWARE.md` §6 and
`tools/j3ptable.py`):

| Role | GPT partition | First LBA | Sectors | Size | Notes |
|---|---|---:|---:|---:|---|
| boot payload | `KERNEL` | 159744 | 40960 | 20 MiB | `j3boot` / later XNU kernelcache + shim; flashed via TWRP/adb or Odin |
| iOS rootfs | `SYSTEM` | 671744 | 4194304 | 2 GiB | raw HFS+ image at partition offset 0 |
| iOS `/private/var` | `userdata` | 4947968 | 10297344 | ~4.91 GiB | second HFS+ image for `/private/var` (or a raw sub-range) |
| scratch / logs | `CACHE` | 262144 | 409600 | 200 MiB | safe scratch, RAM-log testing, temporary helpers |
| recovery | `RECOVERY` | 200704 | 40960 | 20 MiB | TWRP; keep intact as the recovery/backup route |
| hidden | `HIDDEN` | 4866048 | 81920 | 40 MiB | optional extra helpers |

Never write `SBOOT`, `SBOOT2`, `l_*`, `pm_sys`, `PARAM`, `efs`, `prodnv`,
`PERSISTENT`, `PERSDATA`, `FOTA_SIG` or `RESERVED2`.

## Rootfs image

The rootfs is built on the host from the user's own legal iPhone 4S iOS
9.3.5 (13G36) HFS+ root filesystem (the same image m0xnu prepares: mount
the decrypted rootfs, add the small userspace helpers and signed cdhashes
for this port, unmount). `SYSTEM` is exactly 2,147,483,648 bytes
(4,194,304 × 512), so the final raw HFS+ image must be ≤ 2 GiB.

The legacy iPhone 4S layout expects `/private/var` to be its own HFS+
volume. Create it on macOS (or Linux with `mkfs.hfsplus`) and write it to
`userdata` starting at LBA 4947968, e.g. a 1 GiB image:

On Linux with `hfsprogs`: `mkfs.hfsplus -v var var.img` on a 1 GiB raw
file.  On macOS (the current bring-up host):

```bash
mkfile -n 1g out/var.img
D=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -nomount out/var.img | awk '{print $1}')
newfs_hfs -v var -b 4096 "/dev/r${D#/dev/}"
hdiutil detach "$D"
```

`docs/XNU-PORTING-PLAN.md` describes how the XNU shim maps `SYSTEM` to the
root block device and `userdata` to `/private/var`.

## Flashing over USB (TWRP, no microSD)

Use the safety-checked streaming flasher `tools/j3flash.py`: it refuses
bootloader/EFS/modem partitions, checks that the image fits the partition,
streams it through `adb shell dd` (no `/sdcard`, no `/tmp` size limit) and
verifies the first and last 64 KiB by readback.

```bash
# small boot payload (24 KiB)
python3 tools/j3flash.py KERNEL out/boot.img

# later, large images
python3 tools/j3flash.py RECOVERY  recovery.img
python3 tools/j3flash.py SYSTEM    rootfs-j3.raw      # <= 2 GiB
python3 tools/j3flash.py userdata  var.img            # <= 4.91 GiB
python3 tools/j3flash.py CACHE     scratch.img
```

TWRP must be booted and `adb devices` must list it. If `SYSTEM`/`userdata`
are going to be overwritten anyway, no backup is required for the current
LineageOS data; keep `RECOVERY` (TWRP) and never touch the protected
partitions above.

The diagnostic payload itself can also verify storage without writing
user data: M2 reads the GPT, checks the `KERNEL` header and the ext4
superblock in `SYSTEM`, and does a save/restore write test on the last
sector of `CACHE`.

## M2 write test (next hardware run)

`j3boot` now implements CMD24 single-block writes and performs a
non-destructive test on `CACHE`'s last sector: read original → write
pattern `J3BOOT-WR-TEST!!` → read back compare → write original back →
read back compare. Expected screen lines:

```
CACHE wr=1 rd=1 PASS lba=671743
CACHE restore PASS
```
