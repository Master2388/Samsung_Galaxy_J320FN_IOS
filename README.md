# iOS 9 on Samsung Galaxy J3 (2016) SM-J320FN

A clean-room, iteratively validated bring-up of 32-bit XNU / iOS 9.3.5 on
the **SM-J320FN only** (Spreadtrum SC9830 / `sp8835eb`, 4× Cortex-A7,
Mali-400 MP2, 720×1280 Super AMOLED, 1.5 GiB RAM, 8 GB eMMC).

Layout and methodology follow the proven non-Apple ports (m0xnu's iOS
9.3.5 on Exynos 4412, ios-xnu-combo's iOS 12 on OnePlus 2, xnu-hd2, and
hakios/OneiOS tooling), adapted to Spreadtrum's SBOOT/boot.img platform.
See [`docs/HARDWARE.md`](docs/HARDWARE.md) for the full sourced hardware
analysis and differences from those Qualcomm/Exynos ports.

<p align="center">
  <img src="docs/img/home-run149.jpg" width="300" alt="The iOS 9 home screen on a Samsung Galaxy J3">
  <img src="docs/img/hello-run141.jpg" width="300" alt="iOS 9 Setup's Hello screen on a Samsung Galaxy J3">
  <br><em>iOS 9.3.5 on the SM-J320FN: the home screen (Run 149, 23 December 2026) and Setup (Run 141, 22 December 2026). Photos cropped and brightened.</em>
</p>

## Current status

| Milestone | State |
|---|---|
| M0 hardware analysis, boot-image/ODIN tooling, cross-build | done |
| **M1 on-panel diagnostic payload (`j3boot m1-diag`)** | **validated on SM-J320FN** (Run 2): MMU/caches, GICv2 timer IRQ at 100 Hz, GPTIMER timebase (20 ms → 20019 µs), watchdogs fed >55 s, DISPC takeover and moving heartbeat; colour-order fix built for Run 3 (see `docs/BRINGUP-LOG.md`) |
| M1b cold DSI panel init (if bootloader hand-off is not enough) | not needed so far: the bootloader hand-off works |
| M2 SPRD sdhost eMMC driver, partition/rootfs layout | **validated on SM-J320FN** (Runs 3–5): CID/CSD/EXT_CSD, 7456 MB eMMC, full 27-partition GPT map, 24 MHz SDR12, CMD18 multi-block reads, KERNEL header + ext4 SYSTEM superblock verified, CMD24 write + non-destructive CACHE save/restore PASS |
| M3 patched iOS 9.3.5 iPhone4,1 kernelcache + SC9830 shim boots | **done (Run 149)**. **M3a done** (`docs/M3A-FIRMWARE.md`); **M3b done (Run 24)**: XNU boots with console, timers/FIQ, IOKit kexts (corecrypto POST, AppleKeyStore, AIC, AppleS5L8940XIO, AppleFSCompression) and waits for HFS root media (`docs/M3B-XNU-SHIM.md`, `docs/BRINGUP-LOG.md`); **M3c done (Run 26)**: eMMC md0 rootfs + md1 /private/var mounted, launchd runs; **M3d done (Run 149)**: iOS starts through to the Home Screen, 1 to 2 minutes after a reboot. Setup and activation are skipped (`docs/BRINGUP-LOG.md`) |
| M4 framebuffer/HID/storage + launchd/backboardd/Lock Screen | **done (Run 154)**: display, eMMC storage, touch, home and volume buttons, launchd, backboardd and the Lock Screen all work. Left over: the power button is read but switched off in iOS, because the screen cannot be woken again yet |
| M5 SpringBoard/Home Screen, Mali-400 MP2 GPU (Mesa Lima), daily drivers | **in progress**: Home Screen and several apps work (Run 149 on), two CPU cores (Run 152), real battery level and charging symbol (Run 155), and the GPU drew its first triangle in a private test (Run 156). iOS is still slow because it does not use the GPU yet. To do: GPU driver for iOS, Wi-Fi, audio, clock, sleep/wake |

There is **no UART cable** requirement: M1 uses the AMOLED as its console,
an on-screen exception/register dump, a reserved-DRAM ring log and the
hardware watchdogs. See
[`docs/DEBUG-WITHOUT-UART.md`](docs/DEBUG-WITHOUT-UART.md).

The target unit also has a **permanently damaged microSD slot**, so the
whole project is built to work without removable storage: host transfer,
backups and dumps go over USB (TWRP `/tmp` RAM disk + adb, or
Odin/Heimdall), and the iOS rootfs/var work targets internal eMMC
(`SYSTEM`/`userdata`) only. The `sdio_sd` controller is not used.

No Apple, Samsung or Spreadtrum proprietary binaries are stored here. You
supply your own legal iOS 9.3.5 IPSW and stock firmware/backups.

## What M1 actually does

`src/` builds a freestanding ARMv7 bare-metal payload (`out/j3boot.bin`,
~16 KiB) linked at `0x80008000` and packaged into a stock-format J320FN
`boot.img` with `SEANDROIDENFORCE` (`out/boot.img`, `out/j3boot-odin.tar`).

* `start.S` / `vectors.S` / `cpu.c`: SVC/IRQ/ABT/UND/FIQ stacks, BSS
  clear, relocatable high-vector copy at `0x80000000`, identity 1 MiB
  section MMU (peripherals device, DRAM cached, framebuffer/ION uncached),
  caches on, VBAR/high-vector dual setup, C-read exception frames.
* `console/fbcon.c`: real 720×1280 framebuffer text console at the
  bootloader's scanout address `0x9eb74000` (8×8 font 2× scaled, scrolling,
  colour calibration strip, heartbeat bar).
* `drivers/gic.c`: GICv2 distributor/CPU-interface init, SPI target,
  priority, level config and enable for timer SPI 28 (GIC ID 60).
* `drivers/timer.c`: SC9830 GPTIMER0 (32.768 kHz) 100 Hz periodic IRQ on
  timer 0 plus free-running 32-bit timer 1 timebase (`timer_us`,
  `timer_delay_us/ms`).
* `drivers/watchdog.c`: chip (ADI), AP and Cortex-A7 watchdogs unlocked,
  armed with stock Linux margins (15 s / 12 s / 10 s + 1 s CA7 IRQ) and
  refreshed from the timer tick and crash loop.
* `drivers/clocks.c`, `drivers/dispc.c`: display clock gates/mux/divider
  setup for DISPC0/DSI (256/256/76.8 MHz) and real DISPC0 OSD-layer
  takeover of the reserved framebuffer (no panel/DSI reset, preserving
  the bootloader-initialised S6E8AA5X01 video stream).
* `traps.c`: full on-panel and RAM-log crash dump of PC/SPSR/abort state
  and r0–r12, keeping the watchdogs fed so the dump stays readable.
* `log.c`: dual output to fbcon and a 256 KiB persistent ring buffer at
  `0x9ff00000`, decoded by `tools/j3log.py`.

Explicit non-features for M1: no cold panel power-up/DSI PHY init, no
eMMC driver, no XNU/iOS userland yet — those are M1b–M5 in
[`docs/MILESTONES.md`](docs/MILESTONES.md). Nothing is stubbed; the
display hand-off dependency is the same `panel_ready` path the stock
Linux driver uses.

## Build

Requires Python 3 and the Arm GNU `arm-none-eabi` toolchain (tested with
13.2.rel1). Download helper:

```bash
./tools/setup_toolchain.sh   # prints CROSS=<path>/arm-none-eabi-
```

Then:

```bash
make -C src CROSS=/path/to/arm-none-eabi-
# or: export PATH=/path/to/arm-none-eabi/bin:$PATH && make -C src
#     (CROSS defaults to arm-none-eabi-)
make -C src check            # unit tests for mkbootimg/j3log formats
```

Outputs in `out/`:

* `j3boot.elf`, `j3boot.bin` — raw payload, linked at `0x80008000`
* `boot.img` — J320FN Android boot image (stock header offsets, page
  2048, `SEANDROIDENFORCE` footer)
* `j3boot-odin.tar` — ustar package for Odin/Heimdall AP

`tools/mkbootimg.py` can also add `--dt stock-dt.img` if a unit turns out
to require a device-tree blob; by default none is included (the payload
does not parse one).

## Test on the phone (first hardware run)

Read [`docs/DEBUG-WITHOUT-UART.md`](docs/DEBUG-WITHOUT-UART.md) first.
Short version:

1. Back up `boot`, `recovery`, `efs`, `prodnv` over USB in TWRP
   (`dd` to `/tmp`, then `adb pull`; no microSD needed).
2. Flash `out/boot.img` over USB: `adb push out/boot.img /tmp/j3boot-boot.img`,
   then in TWRP dd it to `/dev/block/platform/sdio_emmc/by-name/KERNEL`
   (Samsung names the boot partition **KERNEL**, uppercase; TWRP's
   "Install Image → Boot" maps to it), or flash `out/j3boot-odin.tar`
   via Odin AP. Never flash bootloader/EFS.
3. Reboot. After the Samsung splash you should see a black screen with
   green `J3BOOT m1-diag - SM-J320FN` text, diagnostic lines, the 7-colour
   strip at the bottom and a moving cyan heartbeat bar.
4. Record the screen (photo/video) and, if needed, dump the RAM log at
   `0x9ff00000` to `/tmp`, `adb pull` it, and decode with
   `python3 tools/j3log.py dump.bin`.
5. Report the on-screen values (`pre`/`post` DISPC, GIC, timer, any crash
   screen). Those determine the next fix; see the troubleshooting table in
   the debug doc.

## Repository layout

```
docs/HARDWARE.md           SC9830/SM-J320FN analysis + reference-port diff
docs/MILESTONES.md         M0..M5 roadmap and validation criteria
docs/DEBUG-WITHOUT-UART.md panel console, crash screen, RAM log, flashing
src/                       bare-metal payload (Makefile, linker script, C/asm)
  drivers/                 gic, timer, watchdog, clocks, dispc
  console/                 fbcon + 8x8 font
  lib/                     string, printf
tools/mkbootimg.py         J320FN boot.img + Odin tar builder
tools/check_image.py       ELF/boot.img sanity checker
tools/j3log.py             RAM-log decoder
tools/j3ptable.py          real 27-partition GPT map/LBAs read from the device
tools/j3flash.py           USB streaming partition flasher (protected partitions refused)
tools/setup_toolchain.sh   Arm GNU toolchain downloader
docs/ROOTFS-LAYOUT.md      SYSTEM/userdata rootfs + /private/var layout (no microSD)
docs/XNU-PORTING-PLAN.md   M3 XNU 9.3.5 kernelcache/shim plan for SC9830
tests/test_tools.py        host unit tests
```

## References and attribution

* [square3ang/m0xnu](https://github.com/square3ang/m0xnu) — iOS 9.3.5 on
  Exynos 4412; patched kernelcache/shim architecture, Mali-400 and
  userspace patterns, and the 8×8 font table lineage (GPL-3.0).
* [Mesa](https://www.mesa3d.org/) — the lima OpenGL ES driver, built for iOS
  with m0xnu's patch and glue code (`gpu/ios-gl`; Mesa is MIT-licensed).
* [Maziek123/ios-xnu-combo](https://github.com/Maziek123/ios-xnu-combo) —
  complete iOS 12 + XNU port on OnePlus 2.
* [oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel),
  [Garysss123/xnu-hd2](https://github.com/Garysss123/xnu-hd2),
  [akshaynexus/OneiOS](https://github.com/akshaynexus/OneiOS).
* [hello1everyone1498-design/xnu-j3](https://github.com/hello1everyone1498-design/xnu-j3)
  — archived SC9830 XNU experiment (useful data point; its shim addresses
  are not trusted where they contradict the stock kernel).
* Stock SM-J320FN kernel source (`j3xlte-dev/android_kernel_samsung_j3xnlte`,
  `3.10.100`) and firmware dump (`leddaz-dump-stash/samsung_j3xnlte_dump`)
  for hardware facts only; no vendor files are redistributed here.

### AI assistance

This port was developed by [Master2388](https://github.com/Master2388) with
help from:

* DeepSeek Flash v4.1 1214 (DeepSeek) (m1-m3d)
* Claude Opus 5.6 (Anthropic), through Claude Code (m3d-)

License: GPL-3.0 (see `LICENSE`).
