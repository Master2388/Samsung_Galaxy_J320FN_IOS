# iOS 9 on Samsung Galaxy J3 (2016) SM-J320FN

A step-by-step port of 32-bit XNU / iOS 9.3.5 to the
**SM-J320FN only** (Spreadtrum SC9830 / `sp8835eb`, 4× Cortex-A7,
Mali-400 MP2, 720×1280 Super AMOLED, 1.5 GiB RAM, 8 GB eMMC).

It builds on earlier ports to non-Apple phones, above all m0xnu's iOS
9.3.5 on Exynos 4412, and adapts some of its code. Others are
ios-xnu-combo's iOS 12 on OnePlus 2, xnu-hd2 and the hakios/OneiOS tooling.
See [`docs/HARDWARE.md`](docs/HARDWARE.md) for the full sourced hardware
analysis and differences from those Qualcomm/Exynos ports.

## Current status

| Milestone | State |
|---|---|
| M0 hardware analysis, boot-image/ODIN tooling, cross-build | done |
| **M1 on-panel diagnostic payload (`j3boot m1-diag`)** | **validated on SM-J320FN** (Run 2): MMU/caches, GICv2 timer IRQ at 100 Hz, GPTIMER timebase (20 ms → 20019 µs), watchdogs fed >55 s, DISPC takeover and moving heartbeat (see `docs/BRINGUP-LOG.md`) |
| M1b cold DSI panel init (if bootloader hand-off is not enough) | not needed so far: the bootloader hand-off works |
| M2 SPRD sdhost eMMC driver, partition/rootfs layout | **validated on SM-J320FN** (Runs 3–5): CID/CSD/EXT_CSD, 7456 MB eMMC, full 27-partition GPT map, 24 MHz SDR12, CMD18 multi-block reads, KERNEL header + ext4 SYSTEM superblock verified, CMD24 write + non-destructive CACHE save/restore PASS |
| M3 patched iOS 9.3.5 iPhone4,1 kernelcache + SC9830 shim boots | **done (Run 149)**. **M3a done** (`docs/M3A-FIRMWARE.md`); **M3b done (Run 24)**: XNU boots with console, timers/FIQ, IOKit kexts (corecrypto POST, AppleKeyStore, AIC, AppleS5L8940XIO, AppleFSCompression) and waits for HFS root media (`docs/M3B-XNU-SHIM.md`, `docs/BRINGUP-LOG.md`); **M3c done (Run 26)**: eMMC md0 rootfs + md1 /private/var mounted, launchd runs; **M3d done (Run 149)**: iOS starts through to the Home Screen, 1 to 2 minutes after a reboot. Setup and activation are skipped (`docs/BRINGUP-LOG.md`) |
| M4 framebuffer/HID/storage + launchd/backboardd/Lock Screen | **done (Run 154)**: display, eMMC storage, touch, home and volume buttons, launchd, backboardd and the Lock Screen all work. The power button switches the screen off and on (Run 160) |
| M5 SpringBoard/Home Screen, Mali-400 MP2 GPU (Mesa Lima), daily drivers | **in progress**. Done: Home Screen and several apps (Run 149 on), two CPU cores (Run 152), battery level and charging symbol (Run 155), date and time from the phone's own clock (Run 159), flashlight (Run 160), 4.9 GB of storage (Run 161), the screen put together by the GPU (Run 162), wallpaper (Run 167), app switcher (Run 172), stopwatch and timers (Run 177), apps with OpenGL drawing on the GPU, up to 56 pictures a second (Runs 178 to 184), Settings > About (Run 198), web pages in Safari over a lasting Wi-Fi connection (Run 206), Maps with streets (Run 207), first sounds from iOS through the speaker (Run 237, still a test). To do: sound for everyday use, faster app opening, charging control, real sleep |
| M6 Camera, mobile network and the remaining hardware | **future plans, not started**: rear and front camera, video, calls, SMS and mobile data, Bluetooth, GPS, NFC, cores 3 and 4 (`docs/MILESTONES.md`) |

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

## What works and what does not

As of Run 231 (25 December 2026). Every run is described in
[`docs/BRINGUP-LOG.md`](docs/BRINGUP-LOG.md).

| Works | Not yet |
|---|---|
| Lock Screen, Home Screen, search, keyboard, app switcher (Run 172) | Apps take about a second to open |
| Control Center (Run 163), opened by a workaround | iOS's own detection of the swipe for it |
| Settings, Calculator, Clock, Calendar, Health; Safari with web pages (Run 205), Weather and Stocks with data from the internet (Run 204), finding cities in Weather and Notes (Run 206), Maps with streets and names (Run 215), place pages (Run 211) and Satellite (Run 215) | Notes crashed once at the iCloud sign-in (Run 206), Camera does not start, Music stays open since the sound service runs (Run 233), but playing a song in it is untested, some apps have black bars. 3D buildings in Maps are untested |
| Clock: stopwatch and timers (Run 177), with sound (Run 238) | Alarms are untested; do not rely on them yet |
| Date and time from the phone's own clock (Run 159) | Time changes made in iOS are not saved to that clock |
| The graphics chip puts the screen together (Run 162) and draws for apps that use OpenGL: Maps, and a test cube at 56 pictures a second (Run 184) | Fully smooth: often 35 to 50 pictures a second, fewer at busy moments. Ordinary apps and the Home Screen still draw their parts with the CPU. All apps share one set of graphics memory tables |
| Wallpaper on both screens (Run 167), see-through Dock (Run 169) | Choosing a wallpaper in Settings crashes Settings |
| Touch, Home, volume and power buttons, screen off and on with the panel asleep (Run 218), flashlight, brightness slider (Run 219) | Deep processor sleep (with the screen off the phone uses about 221 mA with Wi-Fi on, now that idle cores rest; Run 225), automatic lock, battery percentage in the status bar |
| Two CPU cores, 491 MiB of RAM for iOS | Cores 3 and 4 |
| eMMC storage, 4.9 GB for apps and data (Run 161), reading at 13 to 17 MB/s (Run 171) | Faster storage |
| Battery level and charging symbol (Run 155) | iOS controlling the charging: the phone charges by itself |
| Wi-Fi (2.4 GHz): on and off, list of networks (Run 196), connecting to a WPA2 network with a password, "incorrect password" (Run 202), internet in apps (Run 204), tick and IP address in Settings, web pages (Run 205), a connection that lasts (Run 206) | Networks without a password or with WPA3 only |
| Saved Wi-Fi passwords in iOS's keychain (Run 200) | |
| Settings > General > About: model, serial number, Wi-Fi address (Run 198) | |
| Ringtones in Settings and key clicks through the speaker, clear but quiet (Run 237), volume buttons with their display (Run 238). Still a test: the sound service runs for the first 15 minutes after a start | Volume slider in Control Center, lock click and charging sound, sound all the time, headphones, microphone, vibration for alerts |
| | Bluetooth, GPS, mobile network, sensors |

## Build and install iOS

The kernel image needs the decrypted iOS 9.3.5 files for `iPhone4,1` in `fw/`
([`docs/M3A-FIRMWARE.md`](docs/M3A-FIRMWARE.md)), a Mac, and the Arm toolchain
(see below). The build that was last tested on the phone:

```bash
bash tools/iosbin/build.sh          # HorizonSetup and library stubs
bash tools/iosbin/build_probe.sh    # fixes and diagnostics loaded into SpringBoard
bash tools/iosbin/build_touchd.sh   # touch and button helper
bash tools/iosbin/build_wifid.sh wifid Preferences      # your own copies of both programs, for Wi-Fi
J3_WIFI=1 J3_VAR=big J3_GL=2 J3_GPU_TEST=3 J3_BATTERY=1 J3_CPUS=2 J3_MEM=big make xnu CROSS=/path/to/arm-none-eabi-
```

This writes `out/xnu-boot.img` for the `KERNEL` partition. The system image has
to be prepared by hand from your own iOS root file system: there is no script
for it, and the steps are spread over `docs/M3D-USERSPACE.md`,
`docs/M3D-MINIMAL-LAUNCHD.md` and the bring-up log. The code hash of every
changed program must be listed in `tools/iosbin/*-trust-cache.txt` before the
kernel is built.

| Build option | Effect |
|---|---|
| `J3_WIFI=1` | Wi-Fi; needs Samsung's firmware files from your own phone in `fw/wifi`, and `out/j3wifi.bin` on `SYSTEM` (`docs/WIFI.md`) |
| `J3_VAR=big` | 4.9 GB for apps and data, on `userdata` (which must be prepared for it first) |
| `J3_CPUS=2` | second CPU core |
| `J3_MEM=big` | 491 MiB for iOS instead of 418 MiB |
| `J3_BATTERY=1` | battery gauge and charger, reading only |
| `J3_GPU_TEST=1..3` | switch the graphics chip on; 2 adds a colour fill, 3 a triangle |
| `J3_GL=1`, `2` | 1: offer the graphics chip to a test program; 2: iOS itself (`backboardd`) draws with it (needs `J3_GPU_TEST`) |

The OpenGL ES library is built separately: `gpu/ios-gl/build_mesa.sh`, then
`gpu/ios-gl/build.sh`.

In iOS, holding volume up and Home for about 10 seconds restarts into TWRP.

## The diagnostic payload (M1)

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

The payload was the first step and is still useful for testing hardware
without iOS. It later gained an eMMC driver (M2). It has no cold panel
power-up/DSI PHY init (M1b in [`docs/MILESTONES.md`](docs/MILESTONES.md)); the
display hand-off dependency is the same `panel_ready` path the stock
Linux driver uses.

## Build the diagnostic payload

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

## Test the diagnostic payload on the phone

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
docs/MILESTONES.md         M0..M6 roadmap and validation criteria
docs/DEBUG-WITHOUT-UART.md panel console, crash screen, RAM log, flashing
docs/BRINGUP-LOG.md        every run: what changed, what happened, what is proven
docs/WIFI.md               Wi-Fi chip: start-up, messages, steps
docs/M3*.md                notes from the kernel and launchd stages
src/                       bare-metal payload (Makefile, linker script, C/asm)
  xnu_loader/              unpacks and starts the iOS kernel
  drivers/                 gic, timer, watchdog, clocks, dispc
  console/                 fbcon + 8x8 font
  lib/                     string, printf
tools/mkxnu_j3.py          patches the iOS kernel and adds our drivers
tools/xnushim_j3/          the drivers: display, eMMC, touch, buttons, battery,
                           second core, graphics, Wi-Fi
tools/iosbin/              helper programs for iOS, trust cache lists
gpu/ios-gl/                OpenGL ES driver bundle (Mesa) and its test program
tools/ios_fw.py, ios_dmg.py  decrypt your own IPSW locally
tools/j3flash_diff.py      writes only the changed blocks
tools/mkbootimg.py         J320FN boot.img + Odin tar builder
tools/check_image.py       ELF/boot.img sanity checker
tools/j3log.py             RAM-log decoder
tools/j3ptable.py          real 27-partition GPT map/LBAs read from the device
tools/j3flash.py           USB streaming partition flasher (protected partitions refused)
tools/setup_toolchain.sh   Arm GNU toolchain downloader
docs/ROOTFS-LAYOUT.md      SYSTEM/userdata rootfs + /private/var layout (no microSD)
docs/XNU-PORTING-PLAN.md   M3 XNU 9.3.5 kernelcache/shim plan for SC9830
tests/                     host tests (Python and C)
```

## References and attribution

* [square3ang/m0xnu](https://github.com/square3ang/m0xnu) — iOS 9.3.5 on
  Exynos 4412; patched kernelcache/shim architecture, Mali-400,
  Wi-Fi interface, WPA2 key exchange and userspace patterns, and the 8×8 font table lineage (GPL-3.0).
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
* Samsung's Linux driver for the SC2331 Wi-Fi chip (`drivers/net/wireless/sc2331`,
  GPL-2.0): the chip's messages and their order.
* Stock SM-J320FN kernel source (`j3xlte-dev/android_kernel_samsung_j3xnlte`,
  `3.10.100`) and firmware dump (`leddaz-dump-stash/samsung_j3xnlte_dump`)
  for hardware facts only; no vendor files are redistributed here.

### AI assistance

This port was developed by [Master2388](https://github.com/Master2388) with
help from:

* DeepSeek Flash v4.1 1214 (DeepSeek) (m1-m3d)
* Claude Opus 5.6 (Anthropic), through Claude Code (m3d-)

License: GPL-3.0 (see `LICENSE`).
