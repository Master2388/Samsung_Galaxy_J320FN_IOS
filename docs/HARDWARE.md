# SM-J320FN / Spreadtrum SC9830 hardware analysis

Target: **Samsung Galaxy J3 (2016), SM-J320FN only** — Spreadtrum SC9830
(`sprd,sp8835eb`, also labelled SC9830A/SC9830i), 4× Cortex-A7, ARMv7-A,
Mali-400 MP2, 1.5 GiB DRAM, 720×1280 Super AMOLED, 8 GB eMMC.

Everything below is taken from the stock SM-J320FN Android 5.1.1 kernel
(`3.10.100`, Samsung `J320FNXXU0ARB1`) and a dump of the stock device. It
is not guessed from the generic SC8830 datasheet; where the two disagree,
the `x35l` / j3xnlte values are listed here.

Sources used:

* `j3xlte-dev/android_kernel_samsung_j3xnlte` (branch `3.10.100`), in
  particular `arch/arm/boot/dts/sprd-scx35l_sharkls_j3xnlte_rev05.dts`,
  `scx35l-sp9830ied-clocks.dtsi`, `sprd-dsi-panel-dsi_s6e8aa5x01.dtsi`,
  `arch/arm/configs/j3xnlte_defconfig`, `arch/arm/mach-sc/board-j3xnlte.c`,
  `arch/arm/mach-sc/Makefile.boot`, `drivers/platform/sprd/timer_sc8830.c`,
  `drivers/platform/sprd/adi.c`, `drivers/watchdog/sprd_wdt_sys.c`,
  `drivers/video/sprdfb/*`, `drivers/clk/clk-sc.c`.
* `leddaz-dump-stash/samsung_j3xnlte_dump`: stock `boot.img` (parsed
  header), decompiled stock device tree (`bootdts/06...dts`), stock
  `fstab.sc8830`.
* `xnu-j3` (hello1everyone1498-design): an archived experiment that booted
  a patched iPhone 4S XNU kernelcache on this same model up to
  "AppleKeyStore starting" by writing diagnostics into 0x9eb74000. Useful
  as a negative/positive data point; its register values are not trusted
  where they disagree with the stock kernel source.

## 1. Memory map

DRAM starts at `0x80000000`, size `0x60000000` (1.5 GiB).

| Physical range | Size | Purpose |
|---|---:|---|
| `0x80000000`–`0x8000001f` | 32 B | high-vector copy written by j3boot (aliased at `0xffff0000`) |
| `0x80000100` | — | tags address used by the stock boot.img |
| `0x80008000` | — | kernel entry (`zreladdr-y` in `Makefile.boot`) |
| `0x85500000` | — | stock ramdisk load address (`chosen/linux,initrd-start`) |
| `0x87800000`–`0x87cfffff` | 5 MiB | SMEM / SIPC (`/memreserve/`) |
| `0x89600000`–`0x8d97ffff` | 67.5 MiB | LTE modem carveout |
| `0x9b23b000`–`0x9eb73fff` | 57.2 MiB | MM / ZSL carveout |
| `0x9eb74000`–`0x9f5fffff` | 10.5 MiB | framebuffer memory `sprd,fb_mem` (3 × 720×1280×4) |
| `0x9f600000`–`0x9fd07fff` | 7.0 MiB | ION overlay carveout |
| `0x9ff00000`–`0x9ff3ffff` | 256 KiB | j3boot persistent RAM log (chosen by this project, unused by stock) |

## 2. Boot chain and image format

Unlike the Qualcomm reference ports (LK/aboot + `fastboot boot`), this
Samsung/Spreadtrum device uses Samsung **SBOOT** on top of Spreadtrum boot
ROM, and has no fastboot interface. Recovery/download mode is Samsung
Odin/Heimdall (Vol Down + Home + Power).

Stock `boot.img` parsed from a J320FN dump (Android 5.1.1 LMY47V):

| Header field | Value |
|---|---|
| magic | `ANDROID!` |
| kernel_size | stock ~10.7 MiB (our payload is ~16 KiB) |
| kernel_addr | `0x00008000` (offset; DRAM base 0x80000000 implicit) |
| ramdisk_addr | `0x01000000` (stock DTS `chosen` lists initrd at 0x85500000) |
| second_addr | `0x00f00000` |
| tags_addr | `0x00000100` |
| page_size | 2048 |
| dt_size | `0x7b800` (stock appends a dt image; our payload does not need it) |
| cmdline | `console=ttyS1,115200n8` |

The stock image is a v0 Android boot image followed by the dt image, the
16-byte `SEANDROIDENFORCE` string and a 1 KiB Samsung signature block.
Custom j3xnlte ROMs reproduce the format with `mkbootimg`
(`BOARD_KERNEL_BASE=0x0`, `kernel_offset=0x8000`,
`ramdisk_offset=0x1000000`, `tags_offset=0x100`) and then append only
`SEANDROIDENFORCE` (`common/bootimg.mk`); the custom bootloader path
accepts that. `tools/mkbootimg.py` does the same.

Note on `kernel_addr`: stock uses `0x8000` while the archived xnu-j3
project packaged its image with `kernel_addr=0x80008000` and reported it
booting. Both link the payload at `0x80008000`. We default to the stock
values; if a unit does not jump into the payload, try
`--kernel-offset 0x80008000` (`make CMD_LINE=...`/extra mkbootimg args)
and record which works.

Partition sizes from the j3xnlte device tree (`BoardConfig.mk`):
`BOOT` and `RECOVERY` partitions are 20 MiB (`0x1400000`); xnu-j3 reports
a practical ~16 MiB payload limit in the bootloader. Our M1 payload is
~16 KiB. Future XNU work must keep the compressed kernel + shim under the
real limit (verify with the device PIT before depending on it).

The bootloader displays the Samsung splash screen and leaves the DSI
panel running at hand-off. The stock Linux driver has an explicit
`panel_ready` / "dispc has already initialized" path for this. We rely on
it in M1 (see §5).

## 3. CPU, interrupts and timers

* 4 × Cortex-A7 (ARMv7-A, VFPv4/NEON), MIDR part `0xC07`.
* **GICv2**: distributor `0x12001000`, CPU interface `0x12002000`
  (DTS `arm,cortex-a15-gic`). Unlike Exynos 4412/A5 (AIC/GIC combo) this
  is a plain GICv2 like the Qualcomm targets.
* **GPTIMER0** at `0x40050000`, four 32-bit timers with stride `0x20`
  (`LOAD +0x00`, `VALUE +0x04`, `CTL +0x08`, `INT +0x0c`, `CNT_RD +0x10`),
  fixed 32.768 kHz clock on SCX35L.
  * Timer 0 is the per-CPU event timer; its interrupt is SPI 28 →
    **GIC ID 60**.
  * Timer 1 is a free-running 32-bit counter used as clocksource.
  * CTL: bit 6 periodic, bit 7 enable, bit 8 new; INT: bit 0 enable,
    bit 3 clear, bit 4 busy.
  * The kernel also exposes `SYSCNT` at `0x40230000` (alarm/count/ctl/
    shadow, 1 ms tick) with IRQs 118/119/121/31 (hwirq).
* APTIMER0/1/2 at `0x40220000` / `0x40320000` / `0x40330000`.
* `j3boot` runs only CPU0 for now; the other three are left parked as the
  bootloader left them (SMP is an M3+ task).
* Global register set/clear: on this chip (`CONFIG_ARCH_SCX35`) Linux's
  `sci_glb_set/clr` performs a read-modify-write at the base register;
  the clock driver also uses set/clear aliases at `+0x1000/+0x2000`.

## 4. Watchdogs

Three watchdogs, all clocked at 32.768 kHz (`drivers/watchdog/sprd_wdt_sys.c`):

| Watchdog | Access | Base | Linux margins |
|---|---|---|---|
| chip | ADI bus | `0x40038040` | 15 s |
| AP | AHB | `0x40290000` | 12 s |
| Cortex-A7 | AHB | `0x40310000` | 10 s, early IRQ at 1 s |

Registers: load low/high `+0x00/+0x04`, ctrl `+0x08`, int clr `+0x0c`,
int raw `+0x10` (busy bit 4), lock `+0x20` (unlock `0xE551`), CA7 IRQ load
`+0x2c/+0x30`. Ctrl bits: int enable 1, count enable 2, new version 4,
reset enable 8. Clock gates live in `AON_APB_EB0` bit 24 (AP watchdog),
`AON_APB_EB1` bit 8 (CA7 watchdog), `AON_APB_APB_RTC_EB` bits 8/9.

The ADI bus controller is at `0x40030000` (`RD_CMD 0x24`, `RD_DATA 0x28`,
`FIFO_STS 0x2c`, empty bit 10); slave registers appear directly at
`0x40038000` for writes (32-bit store with 16-bit payload). ADI clock gate
is `AON_APB_EB0` bit 16.

## 5. Display pipeline

* **DISPC0** at `0x20800000` (IRQs SPI 46/48/49 → GIC 78/80/81).
* **MIPI DSI host** at `0x21800000` (SPRD DSI 1.21a IP, 4 data lanes).
* **Panel**: Samsung `S6E8AA5X01` AMOLED, 720×1280, 4 lanes, video mode,
  `gen-panel-phy-feq = 500000`, H: sync 40/back 90/front 130, V: sync 4/
  back 6/front 14, refresh 60 Hz.
* **Framebuffer**: reserved at `0x9eb74000`, 3 buffers of
  `720*1280*4` bytes; indexed by `SPRDFB` as 32 bpp OSD layer 0 with
  `OSD_CTRL` = `0x8035` (ABGR8888, format 3<<4, R/B swap 1<<15, block
  alpha, enable). `OSD_PITCH` is written as `720` (pixels).
* Linux DISPC register subset (`drivers/video/sprdfb/sprdfb_dispc_reg.h`):
  `CTRL 0x00`, `SIZE_XY 0x04`, `BUF_THRES 0x0c`, `STS 0x10`,
  `OSD_CTRL 0x40`, `OSD_BASE_ADDR 0x44`, `OSD_SIZE_XY 0x48`,
  `OSD_PITCH 0x4c`, `OSD_DISP_XY 0x50`, `OSD_ALPHA 0x54`, `OSD_CK 0x58`,
  `INT_EN 0x70`, `INT_CLR 0x74`, `DPI_CTRL 0x80`, `DPI_H_TIMING 0x84`,
  `DPI_V_TIMING 0x88`, `DPI_STS0 0x8c`, `DPI_STS1 0x90`.
  `DPI_CTRL` bit 4 = software-only update, bit 5 = update; `CTRL` bit 0
  enable, bit 4 start refresh, bit 6 dither, bit 7 power.
* **Display clocks** (`AON_APB_EB1` bit 11 `DISP_EMC`; `AHB_EB` bits 1
  `DISPC0` and 0 `DSI`; `MISC_CKG_EN` bits 0/1 DPHY cfg/ref;
  `AP_APB_EB` bit 18 `AP_CKG`):
  * `0x2150002c` (clk_dispc0): mux `[1:0]` = 2 (256 MHz), div `[10:8]`
    = 0 (÷1).
  * `0x21500030` (clk_dispc0_dbi): mux = 3 (256 MHz), div = 0.
  * `0x21500034` (clk_dispc0_dpi): mux = 3 (384 MHz), div `[15:8]` = 4
    (÷5 → 76.8 MHz; timing is 980×1304×60 = 76.6752 MHz).

M1 keeps the bootloader's panel/DSI state and reprograms only the DISPC
OSD window + clocks, exactly like the stock kernel's panel-ready path. A
full cold panel power-up/init sequence (S6E8AA5X01 DCS commands through
DSI 1.21a PHY) is milestone M1b.

## 6. Storage, input, power, GPU

| Block | Address | IRQ (hwirq) | Notes |
|---|---|---|---|
| eMMC | `0x20600000` | SPI 60 | `sprd,sdhost-3.0`, `sdio_emmc` — **only storage used by this project** |
| microSD | `0x20300000` | SPI 57 | `sdio_sd` — **unused: target unit's slot is damaged** |
| Wi-Fi SDIO | `0x20400000` | SPI 58 | Marlin/SC2331 |
| USB OTG | `0x20200000` | SPI 55 | `sprd,usb` |
| GPU Mali-400 MP2 | `0x60000000` | SPI 39 | 2 pixel processors, 1 GP |
| Touch (IST3038C) | I2C1 `0x70600000`, addr `0x50` | GPIO 142 | 720×1280, 24×24 nodes |
| Touch keys (Coreriver TC350K) | bit-banged I2C GPIO 53/55 | GPIO 90 | home/back/menu |
| Keypad (vol keys) | `0x40250000` | SPI 36 | SCI keypad |
| PMIC SM5701 | I2C2 `0x70700000`, addr `0x49` | GPIO 92 | charger/LEDs |
| Regulators SC2723 | ADI `0x40038000` | — | `sc2723-regulators.dtsi` |
| ALS/prox CM36672P | bit-bang I2C GPIO 8/10, addr `0x60` | GPIO 95 | |
| Accel BMA2x2 | I2C2 addr `0x18` | GPIO 135 | |

Storage note: the eMMC controller is **Spreadtrum `sdhost-3.0`**, not the
DesignWare MSHC at `0x12550000` that xnu-j3 copied from the Exynos shim.
Partition names under `/dev/block/platform/sdio_emmc/by-name/` are
Samsung-style and **not** generic Android names: the boot image partition
is **`KERNEL`** (mounted as `/boot` by TWRP), recovery is **`RECOVERY`**,
plus `SYSTEM`, `userdata`, `CACHE`, `HIDDEN`, `efs`, `prodnv`, etc.
Writing to a non-existent `by-name/boot` path creates a plain file in
devtmpfs and silently does nothing to the real boot partition.

### Actual SM-J320FN eMMC partition table (read by `j3boot` M2)

Device: 15,269,888 sectors × 512 B = **7,456 MiB** (~7.28 GiB) usable,
GPT at LBA 1, 128 entries × 128 B starting at LBA 2, protective MBR type
`0xEE`. CID product name `QN16BB`, EXT_CSD rev 7. (Sectors are 512 B.)

| # | GPT name | First LBA | Last LBA | Sectors | Size |
|---:|---|---:|---:|---:|---:|
| 1 | SBOOT | 8192 | 12287 | 4096 | 2 MiB |
| 2 | SBOOT2 | 12288 | 16383 | 4096 | 2 MiB |
| 3 | l_fixnv1 | 16384 | 18431 | 2048 | 1 MiB |
| 4 | l_fixnv2 | 18432 | 20479 | 2048 | 1 MiB |
| 5 | pm_sys | 20480 | 22527 | 2048 | 1 MiB |
| 6 | psudfixnv1 | 22528 | 24575 | 2048 | 1 MiB |
| 7 | l_ldsp | 24576 | 32767 | 8192 | 4 MiB |
| 8 | l_modem | 32768 | 65535 | 32768 | 16 MiB |
| 9 | l_gdsp | 65536 | 73727 | 8192 | 4 MiB |
| 10 | l_warm | 73728 | 81919 | 8192 | 4 MiB |
| 11 | FOTA_SIG | 81920 | 83967 | 2048 | 1 MiB |
| 12 | l_runtimenv1 | 83968 | 86015 | 2048 | 1 MiB |
| 13 | l_runtimenv2 | 86016 | 88063 | 2048 | 1 MiB |
| 14 | td_runtimenv1 | 88064 | 90111 | 2048 | 1 MiB |
| 15 | td_runtimenv2 | 90112 | 92159 | 2048 | 1 MiB |
| 16 | PARAM | 92160 | 96255 | 4096 | 2 MiB |
| 17 | efs | 96256 | 137215 | 40960 | 20 MiB |
| 18 | prodnv | 137216 | 147455 | 10240 | 5 MiB |
| 19 | RESERVED2 | 147456 | 159743 | 12288 | 6 MiB |
| 20 | **KERNEL** | 159744 | 200703 | 40960 | **20 MiB** |
| 21 | **RECOVERY** | 200704 | 241663 | 40960 | **20 MiB** |
| 22 | PERSISTENT | 241664 | 243711 | 2048 | 1 MiB |
| 23 | PERSDATA | 243712 | 262143 | 18432 | 9 MiB |
| 24 | **CACHE** | 262144 | 671743 | 409600 | **200 MiB** |
| 25 | **SYSTEM** | 671744 | 4866047 | 4194304 | **2 GiB** |
| 26 | HIDDEN | 4866048 | 4947967 | 81920 | 40 MiB |
| 27 | **userdata** | 4947968 | 15245311 | 10297344 | **~4.91 GiB** |

This matches the j3xnlte BoardConfig partition sizes (`BOOT`/`RECOVERY`
20 MiB, `SYSTEM` 2 GiB, `CACHE` 200 MiB, `userdata` 5,272,240,128 B) and
tells us the exact raw LBAs for future XNU rootfs images on internal
eMMC (no microSD): e.g. rootfs candidate ranges inside `SYSTEM` and
`/private/var` inside `userdata`, with `KERNEL` holding the boot image
(20 MiB hard limit) and `CACHE` available as scratch.

Hardware constraint for this project: the target SM-J320FN's microSD slot
is permanently damaged, so the `sdio_sd` controller at `0x20300000` is
never required. All host transfer/backup/log retrieval goes over USB
(TWRP adb + `/tmp` RAM disk, or Odin/Heimdall). The iOS rootfs and
`/private/var` must live entirely in internal eMMC partitions
(`SYSTEM`/`userdata`/`CACHE`), not on removable storage.

## 7. Debugging without UART

Stock cmdline uses `console=ttyS1,115200n8`; `ttyS0` is UART0 at
`0x70000000` and `ttyS1` is UART1 at `0x70100000` (SPI 3, 0x70100000
clock 26 MHz). Reaching it needs a UART cable, which we do not have.
M1 uses:

1. an on-panel framebuffer console at `0x9eb74000`,
2. an on-panel exception screen with PC/abort/register dump,
3. a 256 KiB RAM ring log at `0x9ff00000` (`tools/j3log.py`),
4. watchdog feeding and crash loops so a hang does not silently freeze.

See `docs/DEBUG-WITHOUT-UART.md`.

## 8. Differences from the reference ports

| Topic | m0xnu (Galaxy S3 / Exynos 4412, iOS 9.3.5) | ios-xnu-combo (OnePlus 2 / MSM8994, iOS 12) | xnu-hd2 (HD2 / QSD8250) | OneiOS | **J320FN / SC9830** |
|---|---|---|---|---|---|
| CPU | 4× Cortex-A9 | 4× Cortex-A53 (ARMv8, 32-bit iOS) | 1× Scorpion | many arm64 | 4× Cortex-A7 |
| Interrupts | Exynos AIC translated to GIC FIQ | GICv2/v3 + ITS | GIC/QSD | hosted Linux | **plain GICv2** |
| Timers | Exynos MCT (24 MHz) | arch timer + GPT | GPT/arch timer | hosted | **GPTIMER0 32.768 kHz + SYSCNT**, no arch-timer use in stock |
| Boot chain | U-Boot chainload from `boot` via fastboot | LK `fastboot boot` | fastboot | Android/Linux host | **Samsung SBOOT + boot.img, Odin only** |
| Display | Exynos FIMD0 + DSIM0 + S6E8AA0 | MDP5 DSI | MDP4 | KMS bridge | **SPRD DISPC0 + DSI 1.21a + S6E8AA5X01**; bootloader leaves panel on |
| Storage | Exynos dw_mmc | SDHCI via shim | SDCC | Linux fs | **SPRD sdhost-3.0** at `0x20600000` |
| GPU | Mali-400 MP4 (Mesa Lima) | Adreno 430 | — | Turnip | **Mali-400 MP2** (same Lima family, 2 PP) |
| Input | Melfas MMS114 | Synaptics | Type2A | evdev bridge | **Imagis IST3038C** + Coreriver tkey + keypad |
| USB | DWC2 OTG / fastboot | DWC3 | DWC2 | — | **SPRD USB** `0x20200000` |
| Debug | fastboot usb log / ramoops | USB CDC-ACM | UART | host logs | **no UART → panel console + RAM log** |
| Image size | FIT in CACHE; boot from U-Boot | boot.img via fastboot | boot.img | directory | **20 MiB boot partition (~16 MiB practical)** |

Architectural consequences for the iOS 9 port:

* The XNU kernel side can follow m0xnu (32-bit ARMv7 iPhone4S 9.3.5
  kernelcache + injected shim, userspace daemons in the HFS+ rootfs), but
  every SoC entry in the shim changes: A7 CP15/ACTLR details, no AIC
  translation needed, GPTIMER0/SYSCNT instead of MCT, SPRD DISPC instead
  of FIMD, SPRD sdhost instead of dw_mmc, IST3038C instead of MMS114.
* The GPU path is the closest match to m0xnu: Mali-400 MP2 vs MP4, so the
  existing Mali-400 job/MMU driver and Mesa Lima GLES bundle can be
  adapted once the kernel runs.
* Boot/installation is closer to the Qualcomm ports than to m0xnu:
  everything must fit in boot.img (or later in system/cache/userdata
  replaced via recovery); there is no chainloadable U-Boot/fastboot
  escape hatch, so the recovery path is Odin/TWRP reflashing.
