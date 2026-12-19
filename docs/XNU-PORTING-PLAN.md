# M3 XNU 9.3.5 bring-up plan for SM-J320FN (SC9830)

Status: preparation. M1 (display/GIC/timer/watchdog diagnostics) and M2
(internal eMMC read+write path, 24 MHz, CMD18 multi-block, GPT map,
KERNEL/ext4 verification) are validated on hardware. No Apple binaries are
stored in this repository; the user supplies their own legal iOS 9.3.5
(13G36) IPSW and extracted/decrypted files.

## Chosen target userland: iPhone 5 (iPhone5,2 / n42ap), iOS 9.3.5 13G36

The user selected the iPhone 5 IPSW over iPhone 4S (n94ap):

* **Display**: iPhone 5 is 640×1136 (16:9), almost the same aspect ratio as
  the J3's 720×1280 (16:9); iPhone 4S is 640×960 (3:2) and would need
  UI scaling/cropping. This is the main real advantage.
* **LTE/baseband is not usable**: the J3's cellular modem is the
  Spreadtrum SC9830 modem, not an Apple/Qualcomm baseband, and the iOS
  telephony stack is not part of this port; cellular stays out of scope.
* **ARMv7s**: iPhone 5 uses Apple A6 "Swift" (armv7s = ARMv7 + VFPv4 +
  Advanced SIMDv2 + integer divide). J3's Cortex-A7 implements VFPv4,
  NEON and ARM/Thumb SDIV/UDIV, but the n42 kernelcache (S5L8950X) is
  different from m0xnu/xnu-j3's proven n94 (S5L8940X) work, so our
  kernelcache patcher/shim must be built against n42 symbols/offsets.
  If armv7s-specific code (e.g. Advanced SIMDv2 instructions) traps on
  Cortex-A7, fall back to iPhone4S n94 and scale the 3:2 userland to 16:9.
* **Files**: `fw/iPhone5,2_9.3.5_13G36_Restore.ipsw` (local, gitignored);
  extract/decrypt `kernelcache.release.n42`, `DeviceTree.n42ap.img3`, and
  the HFS+ rootfs DMG with 13G36 keys from The Apple Wiki (local only).

## What the reference ports teach us

* **m0xnu** (Galaxy S3, Exynos 4412, iOS 9.3.5) is the closest proven
  architecture: patch the stock ARMv7 `iPhone4,1` kernelcache at build
  time, inject a bare-metal hardware shim for the non-Apple SoC, boot from
  a flashable boot image, then run an HFS+ rootfs with small ad-hoc-signed
  userspace helpers (`HorizonSetup`, touch bridge) in the trust cache.
  m0xnu has working FIMD/DSIM display, eMMC (dw_mmc), Mali-400 GPU (Mesa
  Lima), Melfas touch and audio on iOS 9.3.5.
* **xnu-j3** (archived experiment on this exact SC9830i J3) shows a
  patched ARMv7 XNU kernelcache in a J3 `boot.img` booting as far as
  `"AppleKeyStore starting"` with diagnostic HUD output drawn into
  0x9eb74000. It did not reach launchd, and its hardware layer contains
  wrong SC9830 details (e.g. eMMC at `0x12550000` DW MSHC instead of the
  real SPRD `sdhost-3.0` at `0x20600000`, and Exynos-leftover timer/CPU
  definitions). Treat its kernelcache patch offsets and string/PC hints as
  leads only; the hardware side is superseded by our validated M1/M2 code.

## Source files needed (never committed)

From the user's own `iPhone4,1_9.3.5_13G36_Restore.ipsw`:

1. decrypted `kernelcache.n94.macho` (18.9 MiB image seen in reference
   tooling),
2. decrypted `DeviceTree.n94ap.bin`,
3. decrypted HFS+ root filesystem image `rootfs.raw` (≤ 2 GiB to fit
   `SYSTEM`).

Public Apple Wiki keys/IVs for 13G36 can be used by a local fetch/decrypt
script (m0xnu's `tools/fw.py` pattern), but keys, blobs and decrypted images
stay in the host's local ignored directory (`fw/`, never in git). Install
`fw/` to `.gitignore` before extracting.

## Kernelcache in the 20 MiB KERNEL partition

`KERNEL` is 40,960 sectors = 20,971,520 bytes. The raw kernelcache is
≈18.9 MiB, leaving ~2 MiB for the SC9830 shim, boot header and alignment.
xnu-j3 reported a practical 16 MiB bootloader load limit and compressed the
kernel with a small inflate stub; measure the real limit on our device
first (a test image with a payload size sweep) before choosing between:

* raw kernelcache + shim if ≤20 MiB and the bootloader accepts it, or
* xnu-j3-style zlib-compressed kernelcache + in-shim inflate (or
  m0xnu-style symbol/prelink trimming) if the bootloader caps at 16 MiB.

Our `boot.img` has no ramdisk/dt; xnu-j3 also used dt_size=0 and
kernel_addr=0x8000, matching stock. The SC9830 shim runs from 0x80008000
like M1, with the high-vector/MMU setup already proven.

## SC9830 shim: replacing m0xnu's Exynos hardware layer

| m0xnu (Exynos 4412) | SM-J320FN (SC9830) | Proven basis in this repo |
|---|---|---|
| MCT 24 MHz timer, AIC→GIC translation | GPTIMER0 32.768 kHz, timer0 SPI 28 = GIC ID 60, timer1 free-running | `src/drivers/timer.c`, validated 100 Hz IRQ |
| Exynos GIC/FIQ glue | native GICv2 0x12001000/0x12002000, group 0 observed (`grp=0`) | `src/drivers/gic.c`, validated |
| Exynos FIMD0 + DSIM0 + S6E8AA0 | SPRD DISPC0 0x20800000 + DSI 1.21a + S6E8AA5X01, bootloader-lit panel; OSD takeover | `src/drivers/dispc.c`, `docs/HARDWARE.md` §5 |
| dw_mmc eMMC + SH 2 | SPRD `sdhost-3.0` at 0x20600000, 24 MHz SDR12, CMD17/18, write CMD24 | `src/drivers/emmc.c`, validated |
| Melfas MMS114 touch | Imagis IST3038C I2C1 0x70600000/0x50 IRQ GPIO142 (720×1280) + Coreriver tkey + SCI keypad | M4 task |
| Mali-400 MP4 + Mesa Lima | Mali-400 MP2 0x60000000, irq SPI 39; same Lima/job architecture | M5 task (adapt m0xnu `gpu/`) |
| S6E8AA0 panel | S6E8AA5X01: 4 lanes, 720×1280, DCS init sequence in stock DTSI | M1b if cold init needed |

CPU is Cortex-A7 (`MIDR=410fc075`, 4 cores; start `cpus=1`). m0xnu's
Cortex-A9-specific CP15/timer assumptions must be replaced by A7-safe code;
no Exynos AIC/PL310/MCT accesses may remain. The XNU kernelcache's armv7
platform-expert hooks need to be patched to call our shim (mkxnu.py
style), with SC9830 physical addresses and identity-mapped IO.

## Stepwise milestones

1. **M3a — firmware upload & analysis**: user provides decrypted files;
   verify SHA/size; parse kernelcache load address, kext list and strings;
   build a local `fw/` workspace ignored by git.
2. **M3b — XNU reaches our console/HUD**: patch/trampoline kernelcache with
   a minimal SC9830 shim: CPU7/MMU, GICv2, GPTIMER0 timebase/decrementer,
   watchdog feeding, early `kprintf` routed to our 0x9eb74000 framebuffer
   console + RAM log, panic/exception screen. Success: XNU boot banner and
   kext prelink log visible on the AMOLED; WDT stays fed.
3. **M3c — past AppleKeyStore, rootfs mount**: implement the storage KPI
   hooks used by the kernel's HFS+ layer backed by our eMMC driver reading
   `SYSTEM` (root) and `userdata` (`/private/var`); trace xnu-j3's stalled
   `AppleKeyStore` path (PC-relative refs to the `"AppleKeyStore starting"`
   string at VA `0x80fb70a2` in its kernelcache; logger helper `0x80fb6764`)
   using our own binary; validate root mount and `/sbin/launchd` exec.
4. **M3d — userspace init**: port m0xnu `HorizonSetup`/touch helpers to
   SC9830 display + IST3038C input, ad-hoc sign and inject cdhashes into
   the trust cache; backboardd → Lock Screen.
5. **M4/M5**: IOKit framebuffer/HID, SpringBoard, Mali-400 MP2 GPU via
   Mesa Lima, then Wi-Fi/audio/battery.

## Debugging constraints

No UART cable and no microSD. Use the M1 framebuffer console/crash
reporter, the 0x9ff00000 RAM ring log (dumped over USB/TWRP `/tmp`), and
the watchdog-fed halt loop. Keep the 20 MiB `KERNEL` image budget in mind
for every shim addition; host tools (`tools/j3flash.py`, `tools/j3log.py`,
`tools/mkrootfs` flow) must never rely on `/sdcard`.
