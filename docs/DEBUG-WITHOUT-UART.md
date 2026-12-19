# Debugging without a UART cable

The SM-J320FN has no exposed UART; stock Android uses `console=ttyS1`
(UART1 at `0x70100000`, 115200n8, IRQ SPI 3) via test pads under the
shield, which needs a disassembly-level cable. We do not rely on it.

## 1. On-panel framebuffer console

The bootloader lights the S6E8AA5X01 panel and scans out the reserved
framebuffer at `0x9eb74000` (720×1280, 32 bpp, DISPC OSD ABGR8888 with
R/B swap). `j3boot` draws there immediately at entry:

* 8×8 font scaled 2× → 16×16 glyphs, 38 columns × 62 rows, 20 px line pitch.
* Pixel values are `0xffRRGGBB` in memory (`0xff000000` black, e.g.
  `0xffff2222` red, `0xff00ff66` green — the same convention proven on
  this panel by the archived xnu-j3 project).
* Bottom strip (y=1254..1271): 7 colour bars (red, green, blue, white,
  yellow, cyan, magenta) to verify the 32-bit channel order, and a moving
  cyan heartbeat bar that advances on each timer interrupt.

Expected screen after a successful M1 boot (exact values vary):

```
J3BOOT m1-diag - SM-J320FN
SC9830 ARMv7 bring-up payload
bootloader entered us at 0x80008000
[MARK] fbcon + ramlog up
build ...
CPU MIDR=410fc075 MPIDR=80000000 (or similar Cortex-A7 values)
boot SCTLR=... (MMU/caches off?)
[MARK] MMU + caches enabled
SCTLR=... TTBR0=80010000
[MARK] clock gates enabled
GIC TYPER=... DCTLR=... GIC CCTLR=...
timer: 20ms wait -> ~20000-25000 us
timer raw=... ticks=0
[MARK] watchdogs armed 15/12/10s
[pre] ctrl=... osd=... base=...
... DISPC/clocks register snapshot ...
[MARK] DISPC takeover done
[post] ctrl=... osd=8035 base=9eb74000 ...
[MARK] IRQs enabled, entering monitor loop
FB=9eb74000 ramlog=9ff00000
t=5s irq=~500 raw=...
```

`timer raw` and `irq` diagnostics are also printed periodically (every
5 s). If the screen is visible but the JPEG-like lines end at a crash
screen, see §3.

## 2. Persistent RAM log

Every console byte is also written to a ring buffer at `0x9ff00000`
(256 KiB total: 64-byte header + ring):

```c
struct j3_ramlog_hdr {  // little endian
    uint32_t magic;       // 0x474c334a "J3LG"
    uint32_t version;     // 1
    uint32_t ring_size;   // 0x3ffc0
    uint32_t write_pos;   // monotonic bytes written
    uint32_t restarts;    // boot count seeing a valid header
    uint32_t last_exc;    // 0 none, 1 undef, 2 svc, 3 prefetch, 4 data, 7 fiq
    uint32_t reserved[10];
};
```

Dump and decode (USB only; TWRP's `/tmp` is a RAM disk and needs no
microSD card):

```bash
# in TWRP (if /dev/mem permits RAM access; skip/length are 4096-byte blocks)
adb shell "dd if=/dev/mem of=/tmp/j3log.bin bs=4096 skip=655360 count=64"
adb pull /tmp/j3log.bin
python3 tools/j3log.py j3log.bin
```

(0x9ff00000 / 4096 = 655360, 0x40000 / 4096 = 64.) Some TWRP kernels
block `/dev/mem` on RAM ranges; if so, this channel can be read later by
adding a small ramoops-style export or via a custom recovery kernel. The
on-screen console remains the primary channel. Whether DRAM contents
survive a watchdog reset depends on the bootloader; the header's
`restarts` field tells you.

## 3. Exception screen

Any undefined instruction, SVC, prefetch/data abort, unexpected IRQ or
FIQ enters `exception_handler_c()` (`src/traps.c`), which:

* clears the screen and prints the exception type, fault PC (adjusted LR),
  SPSR, DFSR/DFAR, IFSR/IFAR, ADFSR, SCTLR/TTBR0 and r0–r12;
* records `last_exc` in the RAM log;
* loops forever reloading the watchdogs (`watchdog_feed()` every few
  hundred ms) so the screen stays lit instead of silently rebooting.

Photograph that screen; the register dump is enough to locate the fault
address in `out/j3boot.elf` with `arm-none-eabi-addr2line`/`objdump`.

## 4. Watchdogs and hangs

All three watchdogs are armed/refreshed with the stock Linux margins
(chip 15 s, AP 12 s, CA7 10 s with 1 s early IRQ). The 100 Hz timer tick
reloads them every ~320 ms. If the CPU hangs with IRQs masked, the
watchdog resets the phone after ≤12 s. The exception loop avoids that so
crash screens can be read.

If the phone reboot-loops instead of showing a crash screen, the watchdog
feed is failing (check the ADI chip-watchdog path first, then AP/CA7; see
`docs/HARDWARE.md` §4) or an interrupt storm occurred.

## 5. Flashing, backup and recovery

You need a J320FN with an unlocked bootloader/TWRP (or Odin download mode
accepting unsigned/custom images, as custom j3xnlte ROMs do). This is the
user's risk; follow these rules:

The target unit has **no usable microSD slot** (and no UART). Everything
goes over USB: TWRP's RAM disk `/tmp` for images/dumps, `adb pull`/`adb
push` to the host, or Odin/Heimdall. Do not depend on `/sdcard` (it may
resolve to missing external storage or unmounted `/data` in recovery).

**Critical partition naming:** the SM-J320FN boot partition is
`/dev/block/platform/sdio_emmc/by-name/KERNEL` (uppercase; TWRP mounts it
as `/boot`), and recovery is `RECOVERY`. There is no `by-name/boot`
partition — `dd of=.../by-name/boot` merely creates an ordinary file if the
directory is writable and reports success while the real boot image stays
untouched.

```bash
# From TWRP over USB, list real partition names and back up KERNEL/RECOVERY:
adb shell "ls -l /dev/block/platform/sdio_emmc/by-name/"
adb shell "dd if=/dev/block/platform/sdio_emmc/by-name/KERNEL of=/tmp/backup-boot.img bs=4096" && adb pull /tmp/backup-boot.img .
adb shell "dd if=/dev/block/platform/sdio_emmc/by-name/RECOVERY of=/tmp/backup-recovery.img bs=4096" && adb pull /tmp/backup-recovery.img .
# also back up efs/prodnv raw if needed:
adb shell "dd if=/dev/block/platform/sdio_emmc/by-name/efs of=/tmp/backup-efs.img bs=4096" && adb pull /tmp/backup-efs.img .
adb shell "dd if=/dev/block/platform/sdio_emmc/by-name/prodnv of=/tmp/backup-prodnv.img bs=4096" && adb pull /tmp/backup-prodnv.img .
```

Flash the diagnostic image (no microSD, no ZIP):

```bash
adb push out/boot.img /tmp/j3boot-boot.img
adb shell
# inside TWRP shell:
ls -l /dev/block/platform/sdio_emmc/by-name/KERNEL   # must be a symlink to mmcblk0pX
dd if=/tmp/j3boot-boot.img of=/dev/block/platform/sdio_emmc/by-name/KERNEL bs=4096
sync
# verify what is actually in the partition:
dd if=/dev/block/platform/sdio_emmc/by-name/KERNEL of=/tmp/readback.img bs=4096 count=8
exit
adb pull /tmp/readback.img
python3 -c "d=open('readback.img','rb').read(); print(d[:8], int.from_bytes(d[8:12],'little'))"
# must print: b'ANDROID!' 16392
```

Reboot after verification.

* **TWRP GUI alternative**: Install → Install Image → select the pushed
  `boot.img` → choose the **Boot** partition (TWRP maps `/boot` to
  `KERNEL`). Do not use Install ZIP — `boot.img` and the Odin tar are not
  ZIPs.
* **Odin/Heimdall**: use `out/j3boot-odin.tar` (contains `boot.img` with
  `SEANDROIDENFORCE`) as AP over USB.

Recover with Samsung stock firmware or your backed-up boot/recovery image
via Odin whenever the payload misbehaves.

## 6. First-run troubleshooting table

| Symptom | Likely cause / next action |
|---|---|
| Old ROM/LineageOS boot animation still loops after "successful" flash | The image was written to a non-existent `by-name/boot` path instead of `by-name/KERNEL` (the dd silently created a file in devtmpfs). Check the partition symlink and verify the readback starts with `ANDROID!`, kernel_size 16392. |
| Stuck on Samsung splash, no J3BOOT text | Bootloader did not enter payload or panel is off. Try packaging with `--kernel-offset 0x80008000` (xnu-j3 used it); check header dt_size/page_size; if bootloader requires a dt image, pass the stock dt image via `mkbootimg.py --dt`. If still nothing, add full cold DSI panel init (M1b) or verify with the xnu-j3 reloc yellow-strip trick. |
| Screen shows old splash pixels only | Entry never reached or our writes went elsewhere; confirm kernel_addr. |
| Garbled colours / text recognizable but wrong colours | OSD format differs from our `0x8035` assumption; inspect `pre/post osd` on-screen values and adjust `DISPC_OSD_CTRL` (channel order bits 4-7 / RB swap bit 15). |
| Screen goes black right after `[MARK] DISPC takeover done` | Clock mux/div or OSD update sequence wrong. The log before the takeover stays in RAM log. Compare `pre` snapshot to restore original register values; try commenting out the mux/div writes in `clocks_display_enable()` and keeping the bootloader's clocks. |
| `timer: 20ms wait -> 0 us` or huge value | GPTIMER0 not clocked / timer1 not running. Check `AON_APB_EB0` gates and CTL `NEW` bit; timer1 uses the same 32.768 kHz as timer0. |
| Heartbeat bar frozen, no `irq=` growth | Timer IRQ not delivered (GIC group/security mismatch or wrong ID). Check printed `GIC TYPER/DCTLR/CCTLR irq60 grp`. Try enabling Group 0 vs Group 1 explicitly, verify SPI 28 → ID 60 mapping. The polling timebase still prints if delay works. |
| Exception screen with prefetch/data abort at low address | MMU table / VBAR/high-vector issue or bad peripheral address. Check fault PC/DFAR and `SCTLR/TTBR0`. |
| Phone resets after ~10-15 s | Watchdog feed failed. Make `watchdog_feed()` skip the ADI chip path or verify ADI registers; disable AP/CA7 start in `watchdog_init()` for a first boot if needed. |
| `t=` grows but `irq` stays 0 | IRQs masked or GIC not delivering; use polling baseline to bring up DISPC first, then fix GIC. |
