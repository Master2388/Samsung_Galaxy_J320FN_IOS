# Hardware bring-up log (SM-J320FN)

## 2026-12-19 — Run 1: first boot of `j3boot m1-diag`

* Flashing: TWRP `dd` to `/dev/block/platform/sdio_emmc/by-name/KERNEL`
  (the boot partition; `by-name/boot` is not a partition). Readback
  verified `ANDROID!`, kernel_size 16392.
* Result (photo IMG_1086): screen showed the framebuffer console up to:

  ```
  J3BOOT m1-diag - SM-J320FN
  SC9830 ARMv7 bring-up payload
  bootloader entered us at 0x80008000
  [MARK] fbcon + ramlog up
  build Dec 19 2026 14:51:54
  CPU MIDR=410fc075 MPIDR=80000000
  boot SCTLR=00c50870 (MMU/caches off?)
  [MARK] MMU + caches enabled
  SCTLR=00c5387d TTBR0=80010000
  ```

  Colour calibration strip visible (correct order). No lines beyond this.
* Diagnosis:
  1. The peripheral (device) 1 MiB section descriptor was `0x00c14`,
     missing the section type bit (`bits[1:0] = 0b10`). All addresses
     below `0x80000000` were therefore fault descriptors after the MMU
     was enabled; the first peripheral read (`AON_APB_EB0` in
     `clocks_init()`) took a data abort.
  2. The high-vector alias was offset by 1 MiB: section `0xFFF00000`
     mapped to physical `0x80000000`, so virtual `0xFFFF0000` resolved to
     physical `0x800F0000`, while the vector block had been copied to
     `0x80000000`. The abort therefore vectored to zeroed memory instead
     of the exception reporter, explaining the silent freeze.
* Fix: device descriptor changed to `0x00c16`; high-vector copy moved to
  physical `0x800F0000` so it aliases correctly at `0xFFFF0000`.
* Status: rebuilt, awaiting Run 2.

## 2026-12-19 — Run 2: M1 fully validated on SM-J320FN

Photo IMG_1088 shows the complete diagnostic screen and a running monitor:

* `CPU MIDR=410fc075 MPIDR=80000000` (Cortex-A7), boot `SCTLR=00c50870`,
  after `cpu_mmu_init()` `SCTLR=00c5387d TTBR0=80010000`.
* GIC: `TYPER=0000fc64 DCTLR=00000003 CCTLR=00000003 irq60 grp=0`.
* Timer: `20ms wait -> 20019 us`; IRQ counter climbs at 100 Hz
  (`t=5s irq=500`, `t=10s irq=1000`, … `t=55s irq=5495`), raw 32-bit
  timebase advances as expected (`t=5s raw=0x282b1`).
* Watchdogs: armed 15/12/10 s and fed continuously for 55 s+ without a
  reset.
* DISPC before: `ctrl=00000051 osd=00000035 base=9eb74000 sz=050002d0
  pitch=000002d0 dpi=00000080 htim=08205a28 vtim=00e00604`; clocks
  `dispc0=00000002 dbi=00000003 dpi=00000403 aon_eb1=04a00f31`.
* DISPC after takeover: `ctrl=000000d1 osd=00008035 base=9eb74000 ...`;
  screen stays live and `dsts` changes between snapshots.
* Heartbeat bar moves rapidly (updated from the 100 Hz timer IRQ).
* One cosmetic bug found by the photo: colour bars are red/blue swapped
  and the "yellow" heartbeat bar is actually cyan (`0xff00ffff`). With
  OSD_CTRL bit 15 (R/B swap) set, the panel renders 0xffRRGGBB with R/B
  exchanged. Fixed by using `OSD_CTRL=0x35` (the bootloader's original
  value) instead of `0x8035`; rebuilt for Run 3.

## 2026-12-19 — Run 2b: colour fix confirmed, M2 driver built

* Photo IMG_1089 (user report): heartbeat bar now cyan after changing
  `DISPC_OSD_CTRL_32BIT` from `0x8035` to `0x0035`.
* Implemented `src/drivers/emmc.c` (polled SPRD sdhost-3.0): clock gate/mux
  (`clk_emmc` parent `clk_384m`, AHB_EB bit 11, 0x21500048), reset, 400 kHz
  ID clock, SDMA single-block reads, CMD0/1/2/3/9/7/16/8(EXT_CSD)/13,
  MBR + GPT partition table printing. Scratch DMA buffer at `0x9fe00000`
  (mapped uncached; above the stock ION carveout).
* `out/boot.img` rebuilt (24592 bytes, kernel 20488). Awaiting Run 3.

## 2026-12-19 — Run 3: M2 internal eMMC first run — PASS (photo IMG_1092)

* `eMMC clk=df47 ctrl=00` (400 kHz ID clock, div 479), `OCR=c0ff8080 ready`.
* CID: `15010051 4e313634 420001b8 cea58400`, product name `QN16BB`;
  RCA=0000, status 0x500; CSD version 3, C_SIZE=4095.
* Selected status 0x700; EXT_CSD rev=7; **15,269,888 sectors (7456 MB)**.
* Card status 0x900, state=4 (Transfer).
* LBA0: MBR `sig=55aa`, protective entry type `ee` LBA1 count 15253503.
* GPT: 128 entries × 128 B at LBA2; printed all 27 partitions
  (SBOOT, SBOOT2, ..., KERNEL 159744..200703, RECOVERY 200704..241663,
  CACHE 262144..671743, SYSTEM 671744..4866047, HIDDEN, userdata
  4947968..15245311). Full table recorded in `docs/HARDWARE.md` §6.
* Colour strip verified: red/green/blue/white/yellow/cyan/magenta with
  cyan heartbeat bar. M2 read path works on the first try.
* Next build (Run 4): 24 MHz SDR12 clock (with 400 kHz fallback),
  CMD18+CMD12 8-sector multi-block read, and content checks: KERNEL
  header must read `ANDROID! ksize=20488`, SYSTEM superblock magic
  `0xef53`.

M1 is done; M2 basic read path is validated. Next: M2b speed/multi-block,
then M3 XNU bring-up (needs a user-supplied iOS 9.3.5 iPhone4,1 image).

## 2026-12-19 — Run 4: M2b 24 MHz + CMD18 multi-block reads — PASS (photo IMG_1093)

* `eMMC fast clk=0707` — 24 MHz SDR12 (div=7) works; EXT_CSD and GPT
  reads completed at the fast clock without falling back.
* CMD18 + CMD12 8-sector multi-block reads work: `KERNEL hdr ANDROID!
  ksize=20488` read back from the KERNEL partition at LBA 159744.
* `SYSTEM ext magic=ef53`, `ext4 blocks=524288 bs=4096`
  (524288 × 4096 = exactly 2 GiB, matching the GPT partition size).
* Monitor loop kept running after the demo (`t=18s irq=1871`), heartbeat
  cyan, colour strip correct. M2 combined read path is solid.
* Also checked the XDA thread linked by the user: it is the same archived
  xnu-j3 experiment already referenced in `docs/HARDWARE.md` (boots a
  patched ARMv7 XNU kernelcache on SC9830i up to AppleKeyStore); its
  storage address (`0x12550000` DW MSHC) is wrong for this device and is
  superseded by our validated SPRD sdhost driver.

Next: M3 XNU bring-up (needs a user-supplied legal iOS 9.3.5 / iPhone4,1
kernelcache + DeviceTree + rootfs).

## 2026-12-19 — M2c build: eMMC write support + host rootfs/XNU prep

* `emmc.c`: CMD24 single-block write with SDMA, R1 response check and card
  ready/transfer-state polling via CMD13. Non-destructive `CACHE` last
  sector write/read-back/restore test added to the demo (expected
  `CACHE wr=1 rd=1 PASS lba=671743` + `CACHE restore PASS`).
* Host tooling: `tools/j3ptable.py` (single source of truth for the 27 GPT
  partitions read from the device), `tools/j3flash.py` (USB streaming
  flasher with protected-partition refusal, capacity check and head/tail
  readback verification; no /sdcard, no microSD). Docs:
  `docs/ROOTFS-LAYOUT.md`, `docs/XNU-PORTING-PLAN.md`.
* `out/boot.img` rebuilt; awaiting Run 5 for the write test. No Apple
  binaries included; M3 next needs the user's own iPhone4S 9.3.5 files.

## 2026-12-19 — Run 5: M2c eMMC write test — PASS (photo IMG_1095)

* `CACHE wr=1 rd=1 PASS lba=671743` — CMD24 single-block SDMA write,
  read-back compare and CMD13 ready polling all work.
* `CACHE restore PASS` — original CACHE sector written back and verified;
  no permanent modification left on the device.
* Monitor loop continued (`t=14s irq=1454 raw=0x748ea`), colours and cyan
  heartbeat correct.
* M2 (internal eMMC, no microSD) is complete for read + single-block write.

## 2026-12-19 — M3 target choice: iPhone 5 (iPhone5,2 / n42ap), iOS 9.3.5

User chose the iPhone 5 IPSW (16:9, LTE) instead of iPhone 4S (3:2).
Notes recorded in `docs/XNU-PORTING-PLAN.md`:

* iPhone5,2 display is 640×1136 (16:9), close to J3's 720×1280 (16:9);
  iPhone4S is 640×960 (3:2), which would need UI scaling/cropping.
* iPhone 5 is **ARMv7s** (A6 Swift: VFPv4, Advanced SIMDv2, integer
  divide); J3 Cortex-A7 supports VFPv4/NEON and SDIV/UDIV, but n42 kernel
  code/offsets are entirely different from m0xnu/xnu-j3's n94 work, so a
  new kernelcache patch/shim pipeline is required. Fallback: iPhone4S
  n94 (proven m0xnu base) if armv7s-specific code cannot run on A7.
* LTE/baseband is not usable on the J3's Spreadtrum SC9830 modem; the
  16:9 userland match is the real advantage.
## 2026-12-19 — M3b build: first XNU 9.3.5 SC9830 image (awaiting Run 6)

* IPSW provided by user (`iPhone4,1_9.3.5_13G36_Restore.ipsw`, sha256
  `4526382a…`) was extracted/decrypted locally with new tools
  `ios_fw.py` / `ios_dmg.py` to `fw/kernelcache.n94.macho`,
  `fw/DeviceTree.n94ap.bin`, `fw/rootfs.hfsx` (M3a, `docs/M3A-FIRMWARE.md`).
* Implemented the SC9830 XNU shim (`tools/xnushim_j3/: shim.c, shim_hw.c,
  fiq.S, taps.S, fb.c, font8x8.c, shim.ld`) and patch/build tools
  (`tools/mkxnu_j3.py`, `tools/mkxnu_j3_loader.py`), adapted from the
  proven m0xnu n94 patch layout (GPL-3.0) with all Exynos hardware
  replaced by validated SC9830 code:
  - GICv2 0x12001000/0x12002000, timer SPI 28 = ID 60 as Group 0 FIQ;
  - GPTIMER0 timer1 32.768 kHz timebase, timer0 one-shot decrementer;
  - ADI/AP/CA7 watchdog feeding with 120 s margins, 1 s idle clamp;
  - framebuffer console at mapped 0x9eb74000 (loader DISPC takeover);
  - fixed-epoch time hooks, halt loop keeping panic screen visible;
  - AIC translation onto GICv2, CPU quiesce/start no-ops (cpus=1).
* Image layout: flat 19,345,408 B (start 0x80001000, top 0x81274000,
  entry 0x800c70c8, DT 0x81258000, boot_args 0x8126d000), compressed raw
  DEFLATE 8,509,437 B, 16 KiB high-RAM loader at 0x93000000, stage1 at
  0x80008000. `out/xnu-boot.img` = 8,534,032 B (fits 20 MiB KERNEL and
  <16 MiB limit), sha256
  `639f026d0d60ebbd68b3db4656a2488e63098c790110fbb2eb32111ea3b4648a`
  (reproducible: deterministic DT random-seed).
  Host tinf test decompresses the exact compressed payload and returns
  Mach-O magic `cefaedfe`.
* No root device configured in M3b (expected eventual "no root device" /
  panic; M3c will add eMMC md0/md1). Awaiting Run 6 photo.

## 2026-12-19 — Run 6: loader passes, XNU stops before timer/fb hook (IMG_1096)

* Photo shows loader completed every stage: flat=19345408 comp=8509437
  adler line, `inflating kernel...`, `inflate ok; verifying...`,
  `copying to 0x80001000...`, `jumping to XNU...`, then stuck >1 min.
  So boot chain/stage1/loader/display/tinf/Adler/copy are all valid.
* XNU did not reach `exy_timer_init` (its first fb attach/print), so the
  hang is before/at very early XNU entry. Added Run 7 diagnostics:
  - entry checkpoint: first ARM instruction at XNU entry 0x800c70c8
    (`mov r1,#0`) branches to a stub at HDR_AREA 0x80001a20 that paints a
    yellow band at physical FB y=1000 (MMU still off) and resumes at
    entry+4. Proves whether XNU entry executes.
  - XNU native early video console enabled via boot_args Boot_Video
    (base 0x9eb74000, 320-bit 720x1280, display=0 text mode, like m0xnu
    --fb); taps.S `exy_cons_putc` now forwards to kernel video console
    putc 0x800ce3c9 until our own fb console is attached.
  - shim `exy_timer_init` attaches the framebuffer console first and
    prints `exy_timer_init: fb attached` before GIC/timer setup.
  - loader and stage1 explicitly enter SVC mode (msr cpsr_c,#0xd3).
* Run 7 image: out/xnu-boot.img size 8,534,032, sha256
  `01610d8a3a6cc846670362da5838da346dbca1df28f1eacc4d0cf8a4001a80be`.

## 2026-12-19 — Run 7 result: XNU entry executes, stops before shim (IMG_1097)

* Photo IMG_1097 shows the loader screen plus the yellow entry band at
  y≈1000, so XNU's entry at 0x800c70c8 definitely executed. No XNU
  text and no shim message: it stops after entry, before our
  framebuffer attach. Run 7's exy_timer_init called
  ml_io_map(0x9eb74000, 720*1280*4 = 3.5 MiB) before printing anything,
  so a stop there would have been invisible.

## 2026-12-19 — Run 8 diagnostics: direct FB mapping + early checkpoint bars

* `mkxnu_j3.py` now adds a page-table entry during `_start`'s MMU setup
  (replaces the after-loop branch at 0x800c7270, before SCTLR.M is
  enabled): maps VA=PA 0x9eb00000 as a 1 MiB section with the same kernel
  section attributes r6 (0x10402, TEX/C/B=0 → strongly ordered/uncached).
  So physical framebuffer 0x9eb74000 is accessible directly after MMU
  enable, without `ml_io_map`.
* Shim core `exy_putc` now attaches `fbcon` directly at 0x9eb74000 on
  the first kernel print (no `ml_io_map`), and `exy_timer_init` prints
  "exy_timer_init entered" and the mapped gicd/gicc/gpt0 addresses
  around each map call, so any hang/failure there is visible.
* Checkpoint bars (8 px high, ARGB) painted alongside the y=1000 yellow
  entry band (all stubs preserve registers/flags for the original code):
  - y=1022 green: `_start` completed MMU+VFP setup, entering arm_init
    (0x800c7480 `bx lr` replaced by branch to stub).
  - y=1038 blue: arm_init first call (0x800be856 → 0x800bded8).
  - y=1054 cyan: arm_init call to 0x80388280 (0x800bea9c).
  - y=1070 magenta: 0x80388280 call to 0x80388134 (0x803883a6).
  - y=1086 dark green: returned from 0x80388134.
  - y=1102 orange: 0x80388280 lookup call (0x803884c8 → 0x80387808).
  - y=1118 white: 0x80388280 lookup call (0x803885ee → 0x803878c0).
  - y=1134 purple: 0x80388280 ml_io_map call (0x803887a8).
  - y=1150 red: 0x80388280 lookup call (0x803887dc).
  - y=1166 teal: 0x80388280 ml_io_map call (0x80388848).
  - y=1182 violet: 0x80388134 lookup call (0x80388168).
* Run 8 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `0579f4f2b2c37bae3fd1314a2de91db33a4ae1da970d42c24ddbb4d69e375afa`.

## 2026-12-19 — Run 8 result: found bug in entry_mark stub (clobbers r1)

* Run 8 photo showed only the same yellow band and no new bars/console.
  Root cause discovered in our own Run 7/8 entry stub: `entry_mark`
  pushed r0-r4/lr, executed the displaced `mov r1,#0`, then popped the
  saved registers — restoring r1 to boot_args (0x8126d000, because
  loader_jump passes boot_args in r1 then moves it to r0 without clearing
  r1). At 0x800c7430 `_start` does `cmp r1,#0; beq 0x800c7468`; with
  r1 != 0 it loads the literal at 0x800c7440 (= 0) into r7 and does
  `bx r7`, jumping to address 0. So Runs 7/8 died at 0x800c743c before
  ever reaching arm_init. Run 6 had no entry stub and entered with r1=0,
  so its hang is still the real unknown.

## 2026-12-19 — Run 9 diagnostics: r1 fix + _start stage checkpoints

* `entry_mark` now executes `mov r1,#0` again after restoring registers.
* Added ARM stage checkpoints inside `_start` (each stub replays the
  displaced 4-byte instruction and paints a bar; saves r0,r1,r3,lr):
  - y=700 red: after pointer relocation setup (0x800c70d8 cpsid if).
  - y=720 orange: page tables zeroed (0x800c7208 mov r6,#2).
  - y=740 yellow: kernel sections mapped + FB section added (0x800c72b8).
  - y=760 green: high-vector mapping done, before cache clean (0x800c7340).
  - y=780 cyan: cache clean/invalidate loop done (0x800c7360).
  - y=800 blue: CPACR VFP enable + ISB done, before CP15 c15 ops
    (0x800c7394 isb).
  - y=820 magenta: CP15 c15 implementation-defined writes done
    (0x800c73b8 mrs fp, CPSR).
  - y=840 white: MMU + caches enabled (0x800c741c mrc CPACR), first
    bar written through the new FB VA mapping.
  - y=1022 green: `_start` complete, entering arm_init (0x800c7480).
* Run 9 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `e87208d9a78ca9b8adb8b9313edde94d8e724c8b97da3ec38efc92b79f6c80f7`.
* Run 9 result: device reported stuck on the loader's `inflating kernel...`
  line. The loader was unchanged from Run 6–8 (same tinf, caches off), so
  this is most likely the slow uncached inflate (no visual progress,
  watchdog not fed until after inflate). Host tinf still decompresses the
  Run 9 payload in 0.26 s and matches `out/xnu_flat.bin`.

## 2026-12-19 — Run 10 loader: inflate progress bar + watchdog feeding

* Added a `TINF_PROGRESS` hook in `tinflate.c` (compiled only in the
  loader, not host tests): calls `tinf_progress(produced, total)` at every
  256 KiB of output.
* `loader_main.c` draws a gray progress bar at x=60..660, y=1220..1252
  before inflate and fills it green in proportion to output; also calls
  `watchdog_feed()` about every 1 MiB so the 300 s margins never expire
  during the slow uncached inflate, and fills the bar before verifying.
* Host test with `-DTINF_PROGRESS` decodes identically to
  `out/xnu_flat.bin`.
* Run 10 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `d8757a64403fc936c36d89213c76bc38a02d089771fb82b8c2572f24c6c4afc6`.
* Run 10 result (IMG_1098): the progress bar appears and had filled
  roughly 40-45% of its width, with comp=8509944 matching the build.
  So the loader/tinf is working, not hung — it is just extremely slow
  with both I-cache and D-cache off (every instruction fetch and data
  access goes to DRAM). The bar stops/moves imperceptibly over a few
  seconds, hence "stuck for a long time".

## 2026-12-19 — Run 11 loader: I-cache-only identity MMU map

* Reused `src/cpu.c` identity-map code in the loader and added
  `cpu_mmu_init_icache_only()`: fills the 16 KiB L1 table (DRAM cached
  attributes for 0x80000000..0xe0000000, device for peripherals below
  0x80000000, non-cacheable for FB/ION 0x9c000000..0xa0000000), sets
  TTBR0/TTBCR/DACR, enables SCTLR.M + SCTLR.I only, leaving D-cache off
  (SCTLR.C=0). Instruction fetch loops run from the I-cache while all
  data writes stay uncached/direct, so no D-cache clean is needed before
  `loader_jump()` turns MMU/caches off and enters XNU.
* Loader sources now include `src/cpu.c` (l1_table in .bss at
  0x93014000; loader binary unchanged at 16,408 bytes; bss zeroed by
  loader start.S before use).
* Host tinf test still matches `out/xnu_flat.bin`; boot.img remains the
  same size (8,534,032 bytes). New sha256
  `9f51ebcd5bbe35883d8cc3dc5824e718b70f190e9e65db49b439a93be4f4e0e3`.
* Run 11 result (IMG_1099): I-cache fixed inflate speed completely
  (progress bar filled, `inflate ok`, `copying`, `jumping to XNU...`).
  Then 6 checkpoint bars appeared: y=700 red, y=720 orange, y=740
  yellow, y=760 green, y=780 cyan, y=800 blue (ep_ptr through ep_cpacr),
  plus the yellow entry band y=1000. Missing: ep_c15 y=820, ep_mmu y=840,
  entry_done y=1022. So `_start` ran through CPACR and stopped at the
  CP15 c15,c0,{0,1} accesses at 0x800c7398..0x800c73b4.

## 2026-12-19 — Run 12: skip Cortex-A9 CP15 c15 power/diagnostic writes

* Those two `mrc/orr/mcr` pairs are Cortex-A9 implementation-defined
  registers (power control c15,c0,0 = PCR; diagnostic c15,c0,1 = Diag,
  used by Apple A5 XNU). On Cortex-A7 they take an undefined-instruction
  exception before the console/shim is attached, hanging right after
  ep_cpacr.
* `mkxnu_j3.py` now patches 0x800c7398 (verified original word
  0xee1fbf10) with an ARM branch straight to 0x800c73b8 (`mrs fp, CPSR`);
  fp is overwritten there immediately, so skipping the PCR/Diag writes
  loses no state needed by Cortex-A7.
* Run 12 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `e4ab19b544642e55a9923438b2e7601805b6a9a9412ed1df320eb162618e09c8`.
* Run 12 result (IMG_1101): ep_c15 magenta (y=820) now appeared; ep_mmu
  white (y=840) and entry_done (y=1022) did not. The stop is now in
  0x800c73b8..0x800c7418 (msr CPSR_x, TLBIALL/ICIALLU, DACR, PRRR/NMRR,
  SCTLR read/modify, or MMU/cache enable). Also realized the FB section
  descriptor we added used the same attrs as XNU kernel RAM (r6=0x10402),
  which under XNU's SCTLR.TRE=1 + PRRR/NMRR is attribute index 0 =
  Normal Write-Back cacheable! So post-MMU checkpoint/console writes went
  into the D-cache and were invisible on the panel — ep_mmu might have
  executed without being visible. Need an uncached descriptor and/or cache
  clean.

## 2026-12-19 — Run 13: uncached FB/ramlog mapping, finer CP15 bars, shim RAM log

* `fb_map` stub now maps both framebuffer 0x9eb00000 and persistent RAM
  log 0x9ff00000 with descriptor attrs r6|0x0c (TEX0=0, C=1, B=1 =>
  attribute index 3; XNU's PRRR TR3=0 => Strongly-ordered/non-cacheable),
  so writes after MMU/caches enable go directly to DRAM/panel.
* Added finer ARM stage checkpoints between ep_c15 and ep_mmu (each stub
  replays its displaced instruction):
  - y=360 green: ep_msr at 0x800c73c4 (after msr CPSR_x)
  - y=380 cyan: ep_tlbi at 0x800c73d0 (after TLBIALL/ICIALLU)
  - y=400 orange: ep_dacr at 0x800c73d8 (after DACR write)
  - y=420 magenta: ep_prrr at 0x800c73e4 (after PRRR write)
  - y=440 light-green: ep_nmrr at 0x800c73f0 (after NMRR write)
  - y=460 purple: ep_sctlr_rd at 0x800c73fc (after SCTLR read/bic)
  - y=480 white: ep_sctlr_wr at 0x800c740c (just before SCTLR write)
* Shim persistent RAM log: added `j3_ramlog_putc()` in shim_hw.c (.drv)
  using the existing j3boot format at 0x9ff00000 (magic J3LG, 64-byte
  header, 0x3ffc0 ring); `exy_putc` mirrors every kernel/shim char via a
  function pointer (core and .drv are >16 MiB apart). `fb_puts/puthex`
  also log, and `exy_halt_restart` logs a halt marker + dsb. Read it in
  TWRP with `dd if=/dev/mem of=/tmp/j3log.bin bs=4096 skip=655360 count=64`
  then `python3 tools/j3log.py j3log.bin` (if /dev/mem allows DRAM reads).
* Run 13 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `5a8250cb866db37a5d3ec3872c2acb198575d3f957992da71875350bb8fc57c2`.
* Run 13 result (IMG_1102): all fine bars y=360..480 appeared (msr,
  TLBI/ICIALLU, DACR, PRRR, NMRR, SCTLR read, just before SCTLR write);
  lower cluster still stops at ep_c15 magenta (y=820), with no ep_mmu
  white (y=840) or entry_done green (y=1022). So the failure is at the
  `mcr p15,0,fp,c1,c0,0` at 0x800c7410 enabling MMU/caches, or at the
  very next translated fetch (0x7414/0x741c).

## 2026-12-19 — Run 14: early high-vector exception decoder page

* Added `tools/xnushim_j3/exc_handler.S` assembled at 0x81273000 (a free
  page in the gap between shim data end 0x812720c4 and topOfKernelData
  0x81274000) and redirected `_start`'s high-vector page pointer literal
  at 0x803e6000 from 0x800c5000 to 0x81273000.
* On any exception it reads DFSR/DFAR (data abort), IFSR/IFAR (prefetch
  abort), or LR with status 0xdead0000|vec (undef/other), disables
  MMU/caches, clears the panel, draws a red vector bar at y=40+vec*12,
  and renders two 32-bit words as 16x16 bit blocks:
  - y=300 green blocks (x=40, 20 px pitch, bit0 leftmost):
    word0 = (vec << 28) | (status & 0x0fffffff)
  - y=340 cyan blocks: word1 = FAR (or LR for undef)
  It then loops forever so the panel stays readable.
* Run 14 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `a15f7c46bf7a44dd7024501e5d0807564ee75d1e7fddb6c5f23c0cf168187017`.
* Run 14 result (IMG_1103): adler=e79593f8 confirms the new image ran,
  but the panel still showed only the old bars (no decoded screen).
  Found a bug in our new handler: it disabled the MMU while executing at
  the high-vector alias 0xffff0000; after clearing SCTLR.M the PC
  fetch moved to physical 0xffff0xxx (not DRAM), hanging before drawing.
  So we still don't know whether the handler was entered.

## 2026-12-19 — Run 15: handler keeps MMU on, draws via mapped FB VA

* `exc_handler.S` no longer disables MMU/caches; it stays at the
  high-vector alias and draws through the uncached FB VA 0x9eb74000
  mapped by the entry patch (disabling MMU at 0xffff0000 cannot work
  without first branching to a physical alias).
* Run 15 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `7c81a35e149a597e41cacbf63fe917c72c5ef5f1e17048009d1474aef2815ffe`
  (flat adler 0xde2786e4).
* Run 15 result (IMG_1104): the loader text at the top vanished while the
  bars at y>=360 remained. That is exactly the handler clear loop
  working for the first ~199 rows then taking a data abort on the next
  unmapped 1 MiB section! Root cause found: the entry MMU patch mapped
  only one 1 MiB section at 0x9eb00000, covering rows 0..198 of the
  3.5 MiB framebuffer (ends 0x9eef8000). The ep_mmu bar at y=840 was
  the first post-MMU framebuffer write, landing in unmapped 0x9ec.. →
  data abort, so MMU/cache enable had actually succeeded! The handler
  then also aborted while clearing past row 199 and looped re-entering
  itself after clearing the top strip.

## 2026-12-19 — Run 16: map the full framebuffer (four 1 MiB sections)

* `fb_map` now maps 0x9eb00000, 0x9ec00000, 0x9ed00000 and 0x9ee00000
  (covers 0x9eb74000..0x9eef8000), all with the same uncached C/B=11
  attributes, plus RAM log 0x9ff00000.
* Run 16 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `0fcefc02976ad916d1692c4332727de81bd5e89c224b831a8e96a150233980fc`
  (flat adler 0xc4a19fe6).
* Run 16 result (IMG_1105): the exception handler ran — it cleared the
  whole panel and drew the red vector bar + green (word0) / cyan (word1)
  bit-block rows. So MMU/cache enable definitely succeeded and some
  later fault was caught. Decoding the 2D block grid from the tilted
  camera photo was ambiguous (perspective/bloom made bit indices
  uncertain), so switch the handler readout to horizontal full-width
  bars that only need vertical decoding.

## 2026-12-19 — Run 17: row-bar exception readout with calibration bars

* `exc_handler.S` now draws full-width horizontal bars:
  - magenta calibration bars at y=10..17, 610..617, 1240..1247
  - red vector bar at y=40+vec*12..+7
  - word0=(vec<<28)|status: 32 green rows, bit i at y=150+i*12..+5
  - word1=FAR/LR: 32 cyan rows, bit i at y=640+i*12..+5
* This makes the photo decode purely a function of vertical position
  (calibrated by the three magenta bars) and independent of horizontal
  perspective.
* Run 17 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `6bcd8a92daf9b78e4bbf34fe78ec07b33824d0d07a896252cc904d66b552a25c`
  (flat adler 0x67e1b4d8).
* Run 17 result (IMG_1107) decoded via calibration bars:
  - red vector bar at y~40+12*1 => vec=1 (undefined instruction)
  - word0 = 0x1EAD0001 = vec1<<28 | (0xdead0001 & 0x0fffffff):
    the handler's non-abort marker, confirming undef vector.
  - word1 = 0x800be31a (LR) => faulting Thumb-2 instruction at
    0x800be318: `mrc p15,0,r4,c15,c0,1` (Cortex-A9 Diagnostic Register),
    followed by bic r4,#0x1100000 and mcr p15,0,r4,c15,c0,1 at
    0x800be31c/0x800be320. So MMU enable + entry completed and early
    Arm platform code hit another Cortex-A9-only CP15 c15 access.

## 2026-12-19 — Run 18: NOP second Cortex-A9 CP15 c15 diag access

* `mkxnu_j3.py` now NOPs the 12-byte Thumb-2 sequence at
  0x800be318 (`1fee304f 24f08874 0fee304f` -> six 16-bit NOPs). r4 was
  set to 0 at 0x800be30a and is not read again until overwritten at
  0x800be40c, so skipping is safe. Scan of the kernel found no other
  real CP15 c15,c0,{0,1} accesses in main kernel text (only these two
  sites patched across Runs 12/18; two hits in prelinked kext data were
  false positives).
* Run 18 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `4bba19eda178801c58859a8ae38004a1663aae76f356781641af4046daf726f5`
  (flat adler 0xd1d5b43a).
* Run 18 result (IMG_1108) decoded from row bars:
  - red vector bar => vec=3 (prefetch abort)
  - word0 = 0x3000000f => status/IFSR = 0x0000000f (permission fault)
  - word1 = 0x81100f18 (IFAR) = first instruction (push) of
    `exy_timer_init`, then located in the .drv region at 0x81100a48
    (inside __PRELINK_TEXT / disabled VXE kext __text).
  So XNU passed entry + arm_init and reached TIMER_INIT_SITE calling our
  timer shim, but XNU's early pmap marks the prelinked-kext text region
  non-executable → prefetch permission fault on the first fetch. Core
  .text padding at 0x800c5110 (kernel __TEXT) is executable.

## 2026-12-19 — Run 19: move entire shim into kernel __TEXT padding

* `mkxnu_j3.py` now links shim.c + fiq.S + taps.S + fb.c + font8x8.c +
  shim_hw.c all into core `.text` at 0x800c5110 (total 3470 bytes <
  3824-byte STUB_AREA). `.drv` is empty (0 bytes).
* Replaced `write_pos % RAMLOG_RING` with a power-of-two 128 KiB ring
  (`write_pos & 0x1ffff`) so GCC does not pull `__aeabi_uidivmod` from
  libgcc into the .drv region (that libgcc helper was still landing in
  non-executable .drv).
* Run 19 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `a04d9e44ed6474a2d4f67e5479c2a77283a02f97614402d501c4a483de42ad46`
  (flat adler 0x9d524ec1).
* Run 19 result (IMG_1109) decoded:
  - red vector bar => vec=4 (data abort)
  - word0 = 0x4000080F => DFSR=0x80F (permission fault, WnR=1 write)
  - word1 = 0xC9C0D000 (FAR) = the VA returned by `ml_io_map(GICD_PA,
    0x1000)`; the first GICD register write at offset 0 faulted. So
    exy_timer_init ran in core (and fbcon messages must have been drawn
    before the fault), but `ml_io_map`'s early map returned a
    non-writable page on this early pmap state.

## 2026-12-19 — Run 20: identity-map peripherals, bypass ml_io_map in shim

* Entry `fb_map` stub now also inserts uncached identity section
  mappings (same r6|0x0c attrs) for peripheral 1 MiB regions:
  - 0x12000000 (GICD 0x12001000, GICC 0x12002000)
  - 0x40000000 (GPTIMER0 0x40050000, ADI 0x40030000/0x40038000)
  - 0x40200000 (AP watchdog 0x40290000)
  - 0x40300000 (CA7 watchdog 0x40310000)
* `shim_hw.c` exy_timer_init uses these physical identity addresses
  directly instead of `ml_io_map`. Removed the now-unneeded entry/call
  checkpoint patches (frees HDR_AREA; exception decoder remains).
* Run 20 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `7bf503ae7d52e37dc8f26cb3aa491cd26784b89899c767fcebba4b66d0ad03b0`
  (flat adler 0x94ed469a).
* Run 20 result (IMG_1110) decoded: still vec=4 data abort, DFSR=0x80F
  (write permission fault page), FAR=0xC9B3D000. Since the shim no longer
  calls ml_io_map, this is a write to another early `ml_io_map` VA from
  XNU's own PE_init_platform (likely the mapped AIC/timer page; XNU's
  early ml_io_map mappings are not writable at this stage on SC9830).
  Need the faulting LR to locate the exact write; extended exception
  readout to a third word.

## 2026-12-19 — Run 21: exception readout adds LR (yellow rows)

* `exc_handler.S` now encodes three words as horizontal row bars:
  - magenta calibration bars y=10..15, 680..685, 1240..1245
  - red vector bar at y=30+vec*10 (height 6)
  - green word0=(vec<<28)|status: 32 rows, bit i at y=130+i*8 (h4)
  - cyan word1=FAR/IFAR/LR: 32 rows, bit i at y=400+i*8 (h4)
  - yellow word2=saved exception LR: 32 rows, bit i at y=710+i*8 (h4)
* Run 21 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `8d1fbf9b751a2035d7c9785c574b6720b72f8666a064880ce825d3ecb43ddac7`
  (flat adler 0x65b656bc).
* Run 21 result (IMG_1111) decoded (threshold >175 to reject adjacent-row
  bleed):
  - vec=4 data abort, DFSR=0x80F (write permission fault)
  - FAR=0xC9B3D000
  - word2 (Abort LR=PC+8) = 0x800C97B4 -> faulting instruction 0x800c97ac
    inside `bzero`/`memset` arm code (0x800c9748 memset / 0x800c9760
    bzero; ARM stmia ip! loop at 0x800c97ac). So XNU is zeroing a
    region whose first page is mapped at VA 0xC9B3D000 and that early
    ml_io_map mapping is not writable (likely video framebuffer mapping
    from boot_args or platform mapping). Need the caller of memset.

## 2026-12-19 — Run 22: encode SVC-mode LR (caller) as word2

* `exc_handler.S` switches briefly to SVC mode on entry to save LR_svc
  (the return address of the caller of the faulting leaf function)
  instead of Abort-mode LR (PC+8 inside the faulting routine), then
  returns to Abort mode to draw. Word2 yellow rows now show that caller
  address so we can identify the XNU call site doing bzero/memset at the
  mapped device/framebuffer VA.
* Run 22 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `c0318fadb85cd1af53b155bf55ee43a9710df4ea64355f4637e491e10f62df49`
  (flat adler 0xc2186558).
* Run 22 result (IMG_1112): user reports **XNU console logs appear before
  the colored bars**! Row-bar decode:
  - vec=4 data abort, DFSR=0x80F (write permission fault page)
  - FAR=0xC3AEA000
  - SVC LR (caller) = 0x8030FB09 -> call site 0x8030fb04 `blx bzero`
    in function 0x8030f960 (allocates ~150 IOKit entries / computes size,
    calls 0x8007b514, then bzero's the newly allocated region before
    writing header fields). This is a normal newly-vm_allocate'd kernel
    page: the fault is likely a legitimate zero-fill/COW or lazy pmap
    permission fault that **XNU's own data-abort handler would resolve**.
  - Our diagnostic exception decoder had replaced XNU's high-vector page
    (0x800c5000 -> 0x81273000), so it intercepted that normal kernel
    fault and halted. Need restore XNU's vectors!

## 2026-12-19 — Run 23: restore XNU exception vectors, keep console

* Removed the early exception-handler page override: the literal at
  0x803e6000 again stays 0x800c5000 (XNU's ExceptionVectorsBase), so
  kernel data/prefetch aborts go through XNU's normal handlers.
* Shim console + persistent RAM log remain active; on a real panic the
  shim's exy_halt_restart keeps the screen/log alive.
* Run 23 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `2331f69713ee69a025e0dae66ad13023b7ac056a5c628811da0c81249e0fe15a`
  (flat adler 0x862c9011).
* Run 23 result (IMG_1113.mov): XNU boots deep into IOKit! Logs seen:
  corecrypto FIPS POST tests (AES/SHA/HMAC/ECDSA/DRBG/RSA) all passed,
  AppleCredentialManager::start, AMFI signature/cs enforcement disabled
  by boot-arg, AppleS5L8940XIO chip-revision A0, AppleARMBacklight
  calibration/start, AppleKeyStore starting (BUILT Aug 19 2016),
  AppleInterruptController::start (_aicVersion=0, _aicNumExtInts=0xc0,
  _aicNumIPIs=4), AppleS5L8940XIO PIO and AXI Errors Enabled — then it
  stops there (screen static, no panic). Early lines were garbled due to
  two consoles drawing over each other (shim fbcon + XNU native vc from
  Boot_Video).

## 2026-12-19 — Run 24: clean console, GIC SPI target, timer heartbeat

* Zeroed boot_args Boot_Video fields so only the shim framebuffer console
  draws (no more overlapping/garbled text).
* GICv2: write `GICD_ITARGETSR[TIMER_IRQ_ID] = 1` (SPI 28 -> CPU0);
  reset target is 0 so the timer SPI/FIQ may never have been delivered!
* Added a moving 4x4 green heartbeat block on FB row 1268..1271 updated
  from exy_set_decrementer every 2 calls: if it keeps moving while logs
  stop, XNU timer/FIQ ticks are alive; if frozen/absent, timer delivery
  is the problem.
* Run 24 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `0f8b271ef103bd866321bcdd462b16f1dadadec013141602e6aae6cd8d33a5b0`
  (flat adler 0xe835b353).
* Run 24 result (VID_20261219_221402925~2.mp4): **M3b succeeds**.
  - Console is clean now (no overlapping native XNU vc). Occasional
    character interleaving is just concurrent kernel threads printing.
  - Green heartbeat block at FB row 1268 moved through frames at
    1 s..20 s (x 248→353→350→362→373→355→408→394), so GPTIMER0
    FIQ/GIC and XNU timer ticks are alive.
  - Full boot log seen: AMFI disabled, `Waiting on <dict ID="0">
    ...IOProviderClass=IOMedia...Content=Apple_HFS...`, corecrypto FIPS
    POST tests passed, AppleCredentialManager, AppleS5L8940XIO (chip A0),
    AppleARMBacklight, AppleKeyStore starting (Aug 19 2016),
    AppleInterruptController::start (version 0, 0xc0 ext ints, 4 IPIs),
    AppleS5L8940XIO PIO/AXI Errors Enabled, IOSurfaceRoot memory
    regions, AppleFSCompressionTypeZlib/Dataless loaded, L2TP domain
    init/complete, PPTP domain init. Then kernel stays alive (heartbeat
    moving) waiting for the HFS root device — exactly the expected M3b
    end state because no root media/md0 exists yet.
* M3c next: flash `fw/rootfs.hfsx` into SYSTEM and implement eMMC-backed
  md0 (root) / md1 (/private/var) block device in the shim.

## 2026-12-19 — M3 target decision update: iPhone 4S (iPhone4,1 / n94ap)

After the iPhone 5 points were explained, the user chose to proceed with the
**iPhone 4S iOS 9.3.5 (13G36)** IPSW and revisit LTE later. This gives us
the proven m0xnu/xnu-j3 n94 kernelcache path and plain ARMv7 (no armv7s
compatibility risk); the 3:2 vs 16:9 difference will be handled in the
display/UI shim. Expected local file:
`fw/iPhone4,1_9.3.5_13G36_Restore.ipsw` (gitignored), plus decrypted
`kernelcache.n94.macho`, `DeviceTree.n94ap.bin` and rootfs.

## 2026-12-19 — Run 25 build: eMMC md0 root / md1 /private/var

* Added `tools/xnushim_j3/emmc.c` (linked in `.drv` at 0x81100a48) porting
  the validated SPRD sdhost-3.0 polled driver into the XNU shim: SDMA
  bounce window at uncached identity 0x9fe00000, CMD17/18 reads,
  CMD24/25 writes with CMD12/CMD13, XNU IOLock serialization, GPTIMER0
  timer1 timeouts.
* Hooked `mdevbdevsw.d_strategy` (0x80404908) -> `exy_md_strategy`;
  `md0` = read-only GPT SYSTEM LBA 671744 size 0x7ffff000, `md1` =
  read-write first 1 GiB of GPT userdata LBA 4947968.  DT
  `MemoryMapReserved-0` renamed to `RAMDisk` with size 0x7ffff000, and
  command line gets `rd=md0`.
* Entry-page-table stub additionally maps eMMC 0x20600000, AHB gate
  0x20e00000, APBCKG 0x21500000 and SDMA scratch 0x9fe00000 uncached.
* Prepared 1 GiB HFS+ `out/var.img` locally (macOS newfs_hfs, sha256
  `232c12b710fb24403b5c44ce80e414e2465d053d80e54503c8878b6b72b6ef2e`).
* Run 25 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `d8e784f4594814bfb820073e3cfc57345e7736d14c23fd2fa87401b52c77f976`
  (flat adler 0x6b756f53).  Awaiting flash of rootfs to SYSTEM and
  var.img to userdata, then boot test.

* Run 25 result (IMG_1114.mov): **root device assigned!** Panel showed
  `BSD root: md0, major 2, minor 0`, `[j3xnu] eMMC CID 'QN16BB'`,
  `[j3xnu] eMMC ready sectors=0`, then XNU panic:
  `undefined kernel instruction` at PC 0x81101446
  (`strex r1, r1, [r2]` in `spin_lock_` used while creating the XNU
  IOLock mutex; Rd == Rt is UNPREDICTABLE and Cortex-A7 traps it).
  Two fixes for Run 26:
  1. `spin_lock_` now gives STREX distinct status/value registers
     (disassembly: `strex r5, r1, [r3]`).
  2. `sdhost_xfer` takes the actual eMMC command index: CMD8
     (SEND_EXT_CSD) was being sent as CMD17, so `ext_csd` held MBR sector
     0 and reported `sectors=0`; CMD8 now reads EXT_CSD and should print
     `sectors=15269888`.
* Run 26 image `out/xnu-boot.img`: 8,534,032 bytes, sha256
  `d13ebcf9a2e3f6467d1105417ea4448a77a3dfcece3a1c3a06ed08c0b5366fff`
  (flat adler 0xb2b7675c).

* Run 26 result (IMG_0013.MOV): **userspace launchd running!** Boot
  completed corecrypto POST, md0 root selection, eMMC init, HFSX root
  mount and launchd bootstrap. Launchd ran for ~2 minutes and logged
  daemon bootstrap messages, then failed restore-datapartition because
  `/usr/libexec/HorizonSetup` is absent from the stock rootfs (launchd
  built-in boot task requires it) and `purplebuddy.budd` was rejected in
  the restore environment.
* Run 27 build: added `tools/iosbin/horizon.c` + `build.sh` (Apple
  clang/ld64 armv7, ad-hoc signed via `tools/codesign.py`), AMFI trust
  cache packing in `tools/mkxnu_j3.py --trust-cache`, and modified
  `out/rootfs-j3.hfsx` (HorizonSetup installed at
  `/usr/libexec/HorizonSetup`, fstab `/dev/md0` + `/dev/md1`).
  `out/xnu-boot.img` sha256
  `4d2f5151e5107ac883a8224c4f62b53cdb5f2b65864323635bf673d6561ce782`;
  `out/rootfs-j3.hfsx` sha256
  `662011a85c13ddfc9f2fbd9427eaf367f6ffc5f896b540a4cf2df2e151f350d6`.
  Awaiting SYSTEM/KERNEL flash + Run 27 boot.

* Run 27 result (IMG_0014.mov): HorizonSetup **ran** (`[J3] HorizonSetup
  starting`) and `mount -vat nonfs` printed `/dev/md0 on / ...` then
  `mount_hfs: Could not create property for re-key environment check:
  No such file or directory` (non-fatal IOKit check warning). Then the
  console stopped before `[J3] HorizonSetup mount status=...`, meaning
  mount_hfs is blocked inside the `mount()` syscall for `/dev/md1`.
  Green heartbeat still moving (timer/FIQ alive), so a kernel thread is
  blocked rather than CPU hung. Run 28 adds panel breadcrumbs around md1
  node creation and each start/lock/transfer of the first I/Os, and
  bounds the CMD13 write-ready polling loop.
* Run 28 image `out/xnu-boot.img`: sha256
  `b7c5c78b84dd9fae8aa63ec2dca56e33be22ab94941dc5ae2a6a9924c1b64fdc`
  (flat adler 0x07af768a).

* Run 28 result (IMG_0015 2.mov): same final line; no `md1` I/O
  breadcrumbs appeared, so the mount syscall had not reached the md1
  strategy. Suspect `mount -vat nonfs` was attempting to remount the
  fstab root entry (`/dev/md0 /`) and hanging there. Run 29 changes
  HorizonSetup to `mount -v -t hfs /dev/md1 /private/var` directly,
  adds a strategy-entry marker for md1 (`[j3xnu] S<n> min=1 cnt=...`),
  and adds `tools/j3flash_diff.py` to write only the ~184 changed 4 KiB
  blocks of the updated rootfs (seconds instead of 7 min).
* Run 29 hashes: `out/rootfs-j3.hfsx` sha256
  `391093415028ef3bf23f3c51998186472050e1d9e75bb40436d70402d144a16c`,
  `out/xnu-boot.img` sha256
  `5dce83210e21fc4c0bbf264652787752517f374bb7586bbf7258e8694ffdd3ad`,
  HorizonSetup cdhash `4d4460e6311983b0b6793af02f1c6143460513b3`.

* Run 29 result (IMG_0016.mov): HorizonSetup direct mount **reached the
  md1 driver**! Entry markers S0..S9 showed HFS metadata reads
  (`cnt=4096 blk=0`, `cnt=512 blk=2`, `cnt=8192 blk=8264`,
  `cnt=32768 blk=0`, all `fl=0x101`). The per-I/O debug lines were
  accidentally suppressed because `io_seq` had already exceeded 40
  during md0 root mount; Run 30 gives md1 its own `md1_io_seq` and adds
  `vl=<exy_var_lba>` + fallback marker `F` to the entry log.
* Run 30 image `out/xnu-boot.img`: sha256
  `a79a3e3fba7a36d197e6e6f495b023b08f89bd3f925c5e8a666812002f3db0cf`.

* Run 30 result (IMG_0018.HEIC): all 10 md1 HFS metadata reads succeeded
  (`S0..S9`, `vl=0x4b8000`, each `md1 R ... LMKTO`; S9 is the 32 KiB
  allocation-bitmap read at LBA+8). Console stops after S9. Added
  post-transfer markers `U` (mutex unlocked), `B` (buf_unmap done),
  `S`/`D` (resid/biodone) for Run 31 to locate whether it stops inside
  strategy completion or later in HFS mount/scan.
* Run 31 image `out/xnu-boot.img`: sha256
  `8082a052e7306f585f1d73b8b2b53b4c1f05734397192be3cdce106c6ee2a6c8`.

* Run 31 result (IMG_0020.HEIC): S9 markers include `LMKTOUB` / `SD`,
  so the strategy completes transfer, unlock, buf_unmap, setresid and
  reaches buf_biodone. Run 32 adds `E` after buf_biodone and prints the
  first four bitmap words read for the 32 KiB md1 transfer (expected
  `0xffffffff,0xffffffff,0xffffffff,0xffffffff` from out/var.img).
* Run 32 image `out/xnu-boot.img`: sha256
  `afed56f181360d4dbab47fca22d9d454933449b946d0344f67850b4d6756eaa9`.

* Run 32 result (IMG_0021.HEIC): S9 printed correct bitmap words
  (`0xffffffff,...`) and `UB`/`SDE` markers, so `buf_biodone` returned and
  the entire md1 strategy finished. The stall is inside XNU HFS RW mount
  after the bitmap scan (likely HFS private hardlink directory creation
  needing the bitmap lock while the allocator scan thread is active).
* Run 33 prep: pre-seeded `out/var2.img` (copied from `out/var.img`) with
  the two HFS+ private directories by creating a hardlink on macOS HFS+
  and removing the test files (`HFS+ Private Data`,
  `.HFS+ Private Directory Data\r`); only 4 4 KiB blocks changed
  (0, 12299..12300, 23561). Flashed those 4 blocks to `userdata` with
  `tools/j3flash_diff.py` (verified, new sha256 starts `9b2ea675...`).
  Kernel unchanged (Run 32 `out/xnu-boot.img`); awaiting boot result.

* Run 33 result (IMG_0024.HEIC): same S0..S9/SDE with mount still stuck;
  pre-seeded private dirs from macOS used four U+0000 prefix chars on
  disk, while XNU kernel's `hfs_private_names` string is UTF-8 U+2400
  (E2 90 80 x4) + "HFS+ Private Data". Patched the two catalog name
  copies (folder record key + thread record data) in `out/var3.img`
  from U+0000 x4 to U+2400 x4 (1 changed block, 12299) and sparse-
  flashed it to userdata; verified.  Awaiting Run 34 boot.

* Run 34 result (IMG_0026.heic): mount now issued two **successful writes**
  S10/S11 to the catalog B-tree header/leaf nodes (`cnt=8192`,
  `fl=0x100`, `blk=98376/98392`, `LMKTOUB`, `SDE`), proving the md1
  write path works too. It then stops (likely private-dir handling
  depends on which on-disk prefix encoding XNU uses). Built `out/var4.img`
  containing BOTH private-folder names (U+2400x4 from var3 and a fresh
  NULx4 one created by macOS hardlink), sparse-flashed 5 blocks to
  userdata (verified, sha starts `379b07c9...`).

* Run 35 result (IMG_0029.HEIC): with both private-dir names present,
  catalog writes S10/S11 disappeared, so XNU found the directories; mount
  still stops after S9 with no further I/O. Run 36 adds a light PC sampler
  in shim_hw/emmc: once the 32 KiB md1 scan read completes, every ~2 s it
  prints `[j3xnu] PC <fiq_lr> n=<count>` via exy_set_decrementer using
  the existing exy_fiq_sample[0]/[2] and a core->drv function pointer;
  kernel flashed on device (TWRP connected) for next boot.
* Run 36 image `out/xnu-boot.img`: sha256
  `d82c48d12338afff37337f8acc65c0ccde236022e3b96e08e3c42abc9cc59d80`.

* Run 36 result (IMG_0030.HEIC): no `[j3xnu] PC` lines at all, so
  exy_set_decrementer was not called after S9 (likely XNU timer/FIQ path
  stalled or CPU spin). Run 37 calls `exy_debug_poll` directly from the
  FIQ handler (fiq.S) on a private 2 KiB FIQ stack after the 32 KiB md1
  read, and once armed it re-arms GPTIMER0 timer0 in 100 ms periodic mode
  as a fallback so FIQs (and PC samples every ~4 s) continue even if XNU
  stops reprogramming the decrementer.
* Run 37 image `out/xnu-boot.img`: sha256
  `afdd257be352ed319af8846c37d5e8aa46fcb8d19272a440a0e9b36c1bc309fc`.

* Run 37 result (IMG_1116.HEIC): instant panic right after
  `GICv2+GPTIMER0 up`: prefetch permission fault at PC=0x81100ef4
  (`exy_debug_poll` in .drv) — FIQ called into .drv early, before XNU
  made prelinked-kext text executable. Run 38 gates the call on
  `exy_dbg_watch` (core data, 0 until after the 32 KiB md1 read) in
  fiq.S; flashed and rebooted.
* Run 38 image `out/xnu-boot.img`: sha256
  `7182ddf510c09e5b79c0f4d19cf73e2734cfbb0637952de6ba9d1be6277fb02b`.

* Run 38 result (IMG_1117.HEIC): no PC lines again; FIQ did not run after
  S9 because timer0 one-shot was not rearmed (XNU timer path stalled).
  Run 39 programs GPTIMER0 timer0 periodic 100 ms directly in strategy
  right after the 32 KiB read completes (plus prints `watch armed`), so
  FIQ/PC sampling should continue regardless of XNU's timer state.
* Run 39 image `out/xnu-boot.img`: sha256
  `ccd25401c20208c02bf9c923439b86c86f6d4a9b4586344268a117b7d666f5b2`.

* Run 39 result (IMG_1118.HEIC): prints `watch armed` after S9 but no
  `PC` lines, despite periodic timer0. Found AIC emulation bug in
  `shim_hw.c`: `AIC_MASK_SET` branch condition swallowed the
  `AIC_MASK_CLR` range and disabled GIC bits (including timer ID60
  bit28 in word1) on unmask writes, and AIC target writes could also
  touch ID60; GIC_WORDS/timer bit was not protected. Run 40 fixes
  `aic_bits` to mask out timer ID60, protects its target register,
  fixes MASK_SET range, re-enables GIC timer ID60/FIQ config before
  arming periodic timer0 at S9, and logs ISENABLER1/GICD/GICC/CPSR.
* Run 40 image `out/xnu-boot.img`: sha256
  `e3d35f7cf7244adfbcfe7acaa06e9bad749c6d1ad8741334f6f267999561143a`.

* Run 40 result (IMG_1119/1120): PC sampler works while inside our
  strategy (`PC 0x800c5394` = fbcon_putc, n increasing per boot), GIC
  state `isr=0x10000000 gd=3 gc=0xf cp=...133` good, but after SDE the
  scan thread stalls with no further FIQs. Run 41 diagnostic: the first
  32 KiB md1 read (allocator bitmap scan in ReadBitmapRange) returns EIO
  once (`aborting HFS allocator scan read`); ScanUnmapBlocks logs the
  error and returns, sets COMPLETED/releases bitmap lock, allowing mount
  to proceed without the scan loop. Watch armed/timer sampling still
  runs.
* Run 41 image `out/xnu-boot.img`: sha256
  `209eb1526acd5dc19db7b2e747ac619c8c55481462ddbb5991dd656e9bb7ccc8`.

* Run 42 prep: reverted the Run 41 EIO diagnostic.  Debug FIQ sampling
  moved off XNU's GPTIMER0 timer0 onto the independent AP system timer
  (SYSCNT 0x40230000, 1 kHz, GIC SPI 31 = ID 63) so XNU owns timer0 and
  its decrementer/scheduler again.  `fiq.S` clears SYSCNT_CTL bit3 and
  logs the interrupt ID; `exy_debug_poll` re-arms SYSCNT +100 ms and
  prints `PC <lr> n=<fiq count> i=<irq id> cp=<SPSR>` every ~500 ms.
  AIC emulation also protects ID63 from mask/target writes.
* Run 42 image `out/xnu-boot.img`: sha256
  `484021e6c2c7b3af5f1d2206219d239e0880d245bf4e1c5e418e6923f109da77`.

* Run 42 result (IMG_1122.HEIC): SYSCNT FIQ works (`i=63`, `isr1=0x90000000`,
  `sys=0x0000fdf9`), but every printed PC was `0x800c53c8` inside our own
  `fbcon_putc` newline path: the 500 ms sampler kept interrupting slow
  console output and recursively printing from the FIQ.  Run 43 skips
  samples with LR in the core shim (`0x800c5110..0x800c6004`) or `.drv`
  strategy (`0x81100a48..0x81124ef8`) and prints kernel PC samples at most
  once per second, so the first post-SDE line will be the stalled kernel PC.
* Run 43 image `out/xnu-boot.img`: sha256
  `2ee663e3e557a2999c9197a0bf7f1a1f69d1f4eaf8204d486d67ab8278c63f80`.

* Run 43 result (IMG_1123.HEIC): no PC lines after SDE because the sampler
  skipped console PCs and no kernel sample was printed; console output
  itself masked IRQ via `exy_putc` (CPSR.I=1 in Run 42 samples), explaining
  the `cp=0x800000b3` values.  Run 44 replaces FIQ console sampling with a
  fixed non-scrolling status strip at y=1250 (`P=<fiq_lr> n=<count>
  i=<irq> c=<spsr>`), drawn directly to the framebuffer from FIQ without
  using `exy_putc`/`fbcon_putc`, updated every 100 ms by SYSCNT ID63.
  This gives a live interrupted PC even while the console is busy.
* Run 44 image `out/xnu-boot.img`: sha256
  `643ddc9fabc40cc63e87f2991934c6c3b769bb6b71fef65335b614d2917c23aa`.

* Run 44 result (IMG_1124.HEIC): bottom strip showed P=800c53c8 (console
  fbcon_putc), n~45, i=63, c=800000b3 but n did not change.  The strip
  top rows were clipped by `scroll_up()` clearing to y=1253; Run 45
  reduces console ROWS to 61 (scroll clear ends y=1233) so the strip is
  readable.  More importantly, add kernel progress trace hooks after
  S9: `buf_biowait` ('W'), `buf_brelse` ('B'), `buf_invalidateblks` ('I'),
  `msleep` ('S'), `wakeup` ('K'), `lck_mtx_lock` ('m'), `lck_mtx_unlock`
  ('u'), `lck_rw_done` ('D').  `trace.S` trampolines in .drv preserve
  args, log a marker only when exy_dbg_watch is set, replay displaced
  instructions, and resume; marker chars append after SDE even if FIQ is
  masked.  This will show exactly how far HFS mount proceeds after the
  S9 read completes.
* Run 45 image `out/xnu-boot.img`: sha256
  `f701267aa1ca8ace9df85369c902fd62b7685a7d1d06b280fedfa1de0305e2fb`.

* Run 45 result (IMG_1125.HEIC): panic right after `GICv2+GPTIMER0 up`
  at PC/FAR `0x81100ae4` (`exy_trace_lck_mtx_lock` in .drv): an early
  `lck_mtx_lock` ran before XNU made prelinked-kext `.drv` text
  executable.  Run 46 moves `trace.S` trampolines and `exy_trace_char`
  into the core __TEXT padding, and moves the font table (`font8x8.c`)
  into `.drv` read-only data to free core space (core 3274 bytes).
  Trace trampolines return immediately via `exy_dbg_watch=0` before
  S9, so no `.drv` execution occurs early.  Also adds trace markers for
  `lck_rw_lock_shared` ('l'), `lck_rw_lock_exclusive` ('x'), and
  `thread_block` ('t').
* Run 46 image `out/xnu-boot.img`: sha256
  `e634e1bcd91ce42d05ee3d34812d45d12689cac88d4b719c9c62eb8b1cdfe8b8`.

* Run 46 result (IMG_1127.HEIC): trace hooks active; huge repeated
  `mu` (lck_mtx_lock/unlock) and occasional `S`/`D`/`W`/`B`/`I` markers
  after S9.  Status strip P=800c5530 (inside core shim trace/console
  code), n=93 then frozen.  Run 47 passes caller LR to `exy_trace_char`
  for every hook and prints at most 4 occurrences of each distinct
  (marker, caller) pair as `\n<marker> <caller hex>` so the looping
  call sites are identified without flooding the console.
* Run 47 image `out/xnu-boot.img`: sha256
  `a9f37312d32134c7ba4ff84e2f268ab1caabbc1c488b4a292e978fc98bec9c00`.

* Run 47 result (IMG_1128..1131.HEIC): status `n` continuously rises
  (169→266→434→592), so the kernel is NOT hung and SYSCNT FIQ works;
  trace flood was mostly unrelated threads (kauth cred locks, IPv6,
  scheduler/lck sleep).  Removed all generic function-entry trace hooks
  and replaced them with 10 targeted HFS mount milestone call-site
  wrappers (`trace.S` `exy_call_1..a`), printing `<1>`..`<a>`:
  1 kernel_thread_start(scanner), 2 hfs_systemfile_lock(bitmap),
  3 ScanUnmapBlocks entry, 4 wakeup(COMPLETED), 5 buf_invalidateblks,
  6 privatedir FILE, 7 privatedir DIR, 8 hfs_remove_orphans,
  9 hfs_erase_unused_nodes, a hfs_recording_init.  This removes all trace
  overhead/flood and pinpoints the next HFS milestone reached or missed.
* Run 48 image `out/xnu-boot.img`: sha256
  `eacd60464e39ec366174f3253d4adcc91b5ca0f63d215ff424c352caba7ada09`.

* Run 48 result (IMG_1133.HEIC): markers `<1><2><3>` appear after S8
  before S9, then `<4><5><6><7><8><9>` after watch armed/SDE; marker `<a>`
  is not expected because 1 GiB non-journaled var has no metadata zone.
  Screen then stays at `P=800c54d4 n=49` (fbcon_putc during marker
  printing) with no HorizonSetup mount status.  Run 49 adds after-return
  markers `<e>` for buf_invalidateblks and `<i>` for
  hfs_erase_unused_nodes, `<b>/<c>` around the final mount lock/unlock
  after erase, and a `<j>..<k>/<z>` wrapper around the
  hfs_MountHFSPlusVolume call in hfs_mountfs (success/error return).
* Run 49 image `out/xnu-boot.img`: sha256
  `0c5599f7f63cb00bcf0ca3e97638958e55d31fac8957bd4db5986adec697d951`.

* Run 49 result (IMG_1135.HEIC, after verifying device had Run48 and
  reflashing): markers now `<j>` before hfs_MountHFSPlusVolume (after S1)
  and `<4><5><e><6><7><8><9><i><b><c><k>` after S9.  All HFS mount
  milestones including buf_invalidateblks return, hfs_erase_unused_nodes
  return, and hfs_MountHFSPlusVolume return success (0) are reached.
  Stall is after `<k>` in hfs_mountfs: non-root path enters inlined
  IOBSDIsMediaEjectable (IOService::serviceMatching / withCString /
  waitForMatchingService) which can wait for a matching IOMedia service.
  Run 50 patches 0x80256378 (`ldr r0,[sp,#92]`) to `movs r0,#0` to force
  the `beq` skip of the ejectable check (internal eMMC is never
  ejectable), and adds markers `<l>` VNOP_IOCTL(DKIOCISVIRTUAL),
  `<q>/<Q>` hfs_generate_volume_notifications, `<r>/<R>`
  hfs_flushvolumeheader, `<s>` kfree at hfs_mountfs exit.
* Run 50 image `out/xnu-boot.img`: sha256
  `2f2108c3d12315f4c5611185ea48a1eff3f2ad7b1e6b238313df47e36860dbf6`.

* Run 50 result (IMG_1136.HEIC/IMG_1151.HEIC): `/private/var` RW mount
  and HorizonSetup succeeded!  TWRP inspection of userdata showed
  block0 attrs 0x80000100→0x80000000 (mounted rw), catalog blocks
  12297–12304 changed, and plist data blocks 23561–23569 containing
  HorizonSetup's disabled/GlobalPreferences/SpringBoard/migration/
  activation plists.  Later screen shows launchd starting SpringBoard
  services (`com.apple.SpringBoard`, backgroundappservices,
  processinvalidation, UserEventAgent-System, adid, aggregated,
  askpermissiond, etc.), then after a while hardware WDT resets to the
  Samsung logo (kernel likely stuck/rebooting after userspace services).
  Run 51 ports m0xnu's AppleKeyStore software backend (device_state=no
  passcode/unlocked, empty config plist, Speck-CBC SW AES,
  wrap/unwrap keys), AKS lock/effaceable bypass patches, non-CPROTECT
  HFS+ cprotect ENOTSUP→0 patches, and IOSurface VRAM-region skip
  patches.  This is the next M3d blocker after mount.
* Run 51 image `out/xnu-boot.img`: sha256
  `1c070a393c78942d1085008e82d437bc66393fceadfbfa798e2afee5a897138d`.

* Run 51 result (IMG_1151/1156.HEIC): AKS/cprotect patches made it further;
  launchd reached wifi services and /System/Library/NanoLaunchDaemons
  diagnostics, then tried `com.apple.purplebuddy.budd`.  Stock rootfs has
  `/System/Library/PrivateFrameworks/SetupAssistant.framework/budd` path
  in dyld cache but no on-disk binary, and launchd logged "not allowed to
  execute", fatal spawn error 16 (EBUSY), then launchd assertion failures
  (0x10/0x9/0x2), stopped logging, and hardware WDT reset to Samsung logo.
  Run 52 (rootfs-only update, kernel stays Run 51): disable the
  `com.apple.purplebuddy.budd` launchd service by renaming its plist to
  `.plist.disabled` in `out/rootfs-j3.hfsx` (backup
  `out/rootfs-j3-run51.hfsx`), avoiding the launchd fatal spawn/assert.
  Sparse SYSTEM diff is 131 4 KiB blocks.

* Run 52 result (IMG_1159.HEIC): disabling `com.apple.purplebuddy.budd`
  removed the launchd fatal-spawn/assert (`0x10`) and NanoLaunchDaemons
  warning; launchd logged a harmless close-EBADF assumes (`launchd+133085:
  0x9`) and then `com.apple.logd.42` exited with abnormal code 1.  Screen
  went quiet after 09:49:07 and the green timer heartbeat stayed at the
  bottom (status sampling not shown), then hardware WDT reset.  TWRP dump
  of userdata (1 GiB) showed only 17 changed blocks vs var4 — all written
  by HorizonSetup; no daemon created logs/caches.  Rootfs `/private/var`
  contains a stock skeleton (tmp, log/asl, db/diagnostics, preferences,
  mobile/Library/...), but md1 is mounted over it and the fresh var image
  had none of those directories, leaving `/tmp -> private/var/tmp` broken
  and logd/containers without writable dirs.
* Run 53: HorizonSetup `seed_var_skeleton()` creates/chowns/chmods the full
  `/private/var` skeleton on the mounted md1 (root:wheel dirs, 501:501
  mobile dirs, tmp 1777, run 775, log/asl, db/diagnostics, log/com.apple.
  xpc.launchd, Keychains, keybags, timezone/icu symlinks, etc.).  Updated
  HorizonSetup CDHash `d224db558bf5f0dfdcd43c68c85183d02b53223a` embedded
  via `--trust-cache`; new `out/xnu-boot.img` sha256
  `14e4bfae1c8974de81b480bc7c2724d1140118ea6a3f1e712ff72d1050bd31d8`.
  Rootfs update (backup rootfs-j3-run52.hfsx) is 122 4 KiB blocks.

* Run 53 result (IMG_1162.HEIC): same launchd tail and logd exit 1.
  TWRP userdata dump (gzip over adb, 47 s) was byte-identical to Run 52
  and still had no `seed_var_skeleton()` dirs.  Root cause found: Run 50
  ended in a WDT reset while `/private/var` was mounted rw, leaving the
  HFS+ volume header attributes `0x80000000` (kHFSVolumeUnmountedBit
  cleared = kHFSVolumeInconsistentMask) and corrupt bitmap/counts (macOS
  fsck_hfs: "volume header needs minor repair").  XNU `hfs_mountfs`
  refuses a non-root rw mount of an inconsistent HFS+ volume with
  EINVAL, so md1 mount failed; `/private/var` fell back to the rootfs
  read-only skeleton, HorizonSetup could not write anything, and logd
  still exited 1.
* Run 54: HorizonSetup runs `/sbin/fsck_hfs -fy /dev/md1` and retries the
  mount if the first mount fails, so repeated WDT resets self-heal the
  var volume.  Repaired the current var image locally into
  `out/var6.img` (volume attrs restored to `0x80000100`; differs from
  device in 3 blocks: 0, 1, 262143).  New HorizonSetup CDHash
  `21787672ae02e6c3a00ce523745c4c0bf593ed4c`; new `out/xnu-boot.img`
  sha256 `44cba7d1f19ca36217d922083e14653f4e19d37de59f581bb7423377c362f1ed`.
  Rootfs update (backup rootfs-j3-run53.hfsx) is 112 4 KiB blocks.

* Run 54 result (IMG_1164.HEIC): HorizonSetup mount failed on the dirty
  volume, ran `fsck_hfs -fy /dev/md1` (repaired successfully, status
  0x0), and the retry entered HFS mount: `<j><1><2><3>` and `watch
  armed` appeared.  Then the console froze inside `fbcon_putc`'s
  `scroll_up()` (status P=800c558c, c=800000b3, n=44): scrolling reads
  back 3.5 MiB from strongly-ordered framebuffer memory and was far too
  slow when the SYSCNT FIQ sampler was active, leading to WDT reset/noise.
  Run 55 replaces console scrolling with a write-only full-screen reset
  when rows fill (no framebuffer reads), suppresses fsck console flood by
  redirecting stdout/stderr to /dev/null (fsck status line still shown),
  and slows the debug FIQ sampler to 250 ms.  New HorizonSetup CDHash
  `a5c8c58a77e1524a051d71111a0d698efa474b2e`; new `out/xnu-boot.img`
  sha256 `0d82d727666a07febd6631d36d2d73a2128c01fa7f2bc226654cc2e883dde7e7`.

* Run 55 result (IMG_1167/1168.HEIC): full/top-partial screen filled with
  garbage glyphs/noise at different boot points (top rows can still show
  normal launchd NanoLaunchDaemons warnings because glyph draws overwrite
  only their cells), while the green heartbeat remained.  Suspect the
  8x8 font table stored in the disabled VXE kext `.drv` region
  (`__PRELINK_TEXT`) is being clobbered late in boot.  Run 56 moves
  `j3_font8x8` into the shim data area (DATA_BASE, below
  topOfKernelData) via a `.drv.data` section and stops prefixing
  font8x8.c to `.drv`; also enlarges the FIQ/heartbeat block to 8x8.
  New `out/xnu-boot.img` sha256
  `6290ac326b516c3454a2448575645ed5718059a72ab801c302cfab7cf60645b7`.  Rootfs/HorizonSetup unchanged (no SYSTEM flash needed).

* Run 56 result (IMG_1172.HEIC) + TWRP inspection: Run 56 kernel was
  confirmed flashed; the var volume mounted (new `/private/var` skeleton
  exists and `/log/fsck_hfs.log` records fsck 09:47:34..09:48:03), but
  noise still fills the screen right after the last readable launchd
  lines.  Moving the font to DATA_BASE did not change it, so the noise
  is likely an active framebuffer overwrite (or console byte stream
  corruption), not just font-table corruption.  Run 57 adds a debug-only
  periodic eMMC checkpoint from the timer hook: every 2 s it writes a
  512-byte diagnostic header (FIQ PC/SPSR, console cursor/fb probes, font
  checksum, RAM-log write_pos) plus the 128 KiB J3LG RAM log ring to raw
  userdata LBA `var_lba+var_sectors+2048` (1 GiB + 1 MiB into userdata,
  outside the HFS volume), readable from TWRP.  New `out/xnu-boot.img`
  sha256 `399b9910bdb476ff7df9f879cd5bfb3f68882f63c35b1531bf17120277434bdc`.

* Run 57 diagnostic result: TWRP read of the checkpoint region at
  userdata+1 GiB+1 MiB was all zeros, so the timer-hook checkpoint never
  ran (possible `id == 0` check or function pointer setup issue).  Run 58
  removes the timer-hook CPU-id condition and adds a guaranteed one-shot
  dump from the first successful md0 read, so we can verify the raw-write
  path and capture the RAM log.  New `out/xnu-boot.img` sha256
  `49b617262d5a701c675d96724f84eb54801a6df7862d035e8da74bcd69b807a0`.

* Run 58 diagnostic result: the one-shot md0-strategy dump worked (header
  `J3DG`, seq `0xdead0001`, ring data contains early-boot log through
  `md0 R 671746+512`), proving the raw-eMMC write path and ring capture.
  The periodic timer-hook dump never ran, so `exy_set_decrementer` is not
  being called by XNU after eMMC init.  Run 59 moves the 2 s checkpoint
  trigger into the successful `exy_md_strategy` path (function pointer to
  core `exy_diag_fill`), so every 2 s of real eMMC I/O refreshes header +
  ring while boot/rootfs reads continue.  New `out/xnu-boot.img` sha256
  `122fcc9317cbecb35ff39e6520d09483cef816c1446cbc05e3c41970be792233`.

* Run 59 diagnostic result: header seq=3 at timer 1,218,418 ticks (37 s)
  with valid font checksum `0xf49f06ef`, fb margins black, cur_row=59,
  and the 3 KB RAM log ending at `AppleInterruptController::start`.
  The 2 s strategy checkpoint fired, but the 128 KiB raw-eMMC write was
  done with IRQs enabled while holding an XNU mutex, so preemption during
  the dump could collide with another eMMC transfer and stop boot at
  varying points.  Run 60 masks IRQ+FIQ around the strategy checkpoint
  dump and adds framebuffer text-grid probes (non-black count, non-
  palette pixel count, checksum) to distinguish normal console text
  from overwritten framebuffer data.  New `out/xnu-boot.img` sha256
  `ff59b15dcbca48bb0580ad4f8beb32eafab00bd4e3dea5474cbbdbbfeac9123e`.

* Run 60 diagnostic result (TWRP dump): header seq=4 timer=1,285,248
  ticks (~39.2 s), font checksum still `0xf49f06ef` (matches source),
  framebuffer margins black, sampled text-grid probe `nb=148 bad=0` and
  checksum `0x34e59180`: the framebuffer contains ONLY normal console
  glyphs (white/black palette), not noise.  RAM log ends at `PPTP domain
  init` (~39 s), before fsck/HorizonSetup/launchd; the board wedges at
  varying early-boot points and the panel noise is a symptom of the
  stall/reset, not framebuffer corruption.  Run 61 replaces the heavy
  128 KiB strategy dump with a 4 KiB snapshot (diag header + last 3584
  bytes of the ring) triggered from `exy_putc` on newlines / every 256
  bytes, skipping while `emmc_in_strategy` is set, so console progress is
  captured through launchd without disturbing HFS I/O.  New
  `out/xnu-boot.img` sha256
  `5f4b328ae592733b6b5906ea3d81622ab11df2e11fac6255a281f324619861a4`.

* Run 61 diagnostic result: snapshot seq=1 at timer 33 s had a bug — the
  console hook read `0x9ff00004` (version field) instead of
  `0x9ff0000c` (`write_pos`), so it dumped once early with stale ring
  bytes and never updated again.  Framebuffer probes still showed clean
  palette pixels (nb=20, bad=0, font ok) at that point.  Run 62 fixes
  the write_pos offset and zero-pads short logs.  New `out/xnu-boot.img`
  sha256 `e170fbd2570bc4677caeb0a42be7dbbf25d26f281bb000e12f89b378ea2fd8aa`.

* Run 62 diagnostic result: snapshot seq=36 at timer 1,326,781 ticks
  (~40.5 s), logpos 3222, last console line is launchd's
  `boot-args = ...`, framebuffer probes still clean (nb=17 bad=0, font
  ok), and TWRP var image is byte-identical to Run 56 (no HorizonSetup /
  fsck writes).  Run 63 adds an additional 4 KiB snapshot refresh from
  the end of `exy_md_strategy` (after locks released, IRQ masked, every
  2 s) so we can tell whether the kernel keeps running after the console
  goes quiet or has wedged.  New `out/xnu-boot.img` sha256
  `66a0cd98ae2b9c9acf5d93a8aa732cc4b59b8f9a4afc5fcb0e904a88ffb686b6`.

* Run 63 diagnostic result: strategy+console snapshots reached seq=60,
  logpos=7495: fsck ran (`fsck status=0x0`), `/dev/md1` mounted, and
  HorizonSetup finished (`mount status=0x0`, `HorizonSetup done`).
  Framebuffer probes still clean (nb=244 bad=0, font ok); var image
  differs from Run 62 only in block 0 (mount/HFS header update).
  Run 64 disables the console-hook eMMC snapshots (leaving only the
  post-strategy snapshot every 2 s, after locks are released and IRQ
  masked) to see whether console-context eMMC writes are what stalls
  launchd right after user-space console writes.  New `out/xnu-boot.img`
  sha256 `c2f1a13e7404bb4cc8fb5229786041f045cc0b3dc976bffd1bc954bbd7e0c190`.

* Run 64 result (IMG_1174.HEIC): launchd panicked during dyld's
  `shared_region_map_and_slide_np` syscall 438 inside `_copyin`
  (`pc=0x800c874c` ldm, `far=0xe`, unaligned kernel data access), with
  `cpsr=0x200001d1` in FIQ mode (I=F=1) and stale SVC-bank registers
  from the copyin loop (`sp=0xca76bb30`, `lr=0x802ff641`).  Run 65 adds
  persistent-RAM FIQ-entry diagnostics (interrupted SPSR mode, path
  counters, last LR/SPSR, and an 8-entry ring) copied into diag header
  words 33..62, plus a one-shot raw-eMMC snapshot when the console sees
  the panic banner.  To keep the core TEXT shim under the 0xef0-byte
  padding budget, `trace.S` milestone wrappers move to the `.drv`
  region (already executable by HFS mount time).  New `out/xnu-boot.img`
  sha256 `e9161db5dc88afd0d608575c8f63ebdbf3b8be05db1ed77f66c8dc18ab35b53f`.

* Run 65 result (IMG_1177.HEIC): boot stopped at `PPTP domain init` with a
  healthy framebuffer and green heartbeat, then WDT noise; no panic screen
  and the snapshot stayed at seq=2 (~35 s).  FIQ diagnostics up to that
  point: 358 FIQs, all entered from SVC (`bad_sb=0`), 0 nested FIQ,
  354 I=0 path / 4 I=1 path, so nested FIQ is ruled out.  Run 66 drops the
  per-character `.drv` console callback and the old HFS milestone markers
  (also moving `trace.S` out of the build to avoid out-of-range Thumb
  branches), and hooks the unaligned-data-access panic call site
  (`0x800cca2c`) directly with a core-shim wrapper that takes the raw-eMMC
  diagnostic snapshot before entering panic.  This guarantees a panic-time
  snapshot containing the FIQ entry diagnostics at the fault instant.
  New `out/xnu-boot.img` sha256
  `7d7b55daf6f0cf61c58bef0ed8c43c347da3340ebe65fe07b62c7b1581a248c3`.

* Run 66 result (IMG_1177-like / diag66): same stop at `PPTP domain init`
  with no panic and no panic snapshot.  Root cause found in the diagnostic
  build itself: `shim_data` grew from 0x4f68 to 0x5010 bytes, pushing the
  trust-cache page and DT RAMDisk from 0x81273000/0x81274000 to
  0x81274000/0x81275000 while `topOfKernelData` moved to 0x81278000, so
  the RAMDisk range began inside kernel data.  Run 67 shrinks the FIQ
  diagnostic array/ring to 96 bytes so `shim_data` is 0x4ff0, restoring
  the exact Run 64 memory layout (top/rootdisk 0x81274000) while keeping
  the direct panic snapshot hook.  New `out/xnu-boot.img` sha256
  `96cdcc836cef92b71cdc4617c933bf4e445cf779935145eea1545f20b07d31ae`.

* Run 67 result (diag67): snapshot seq=2 showed the last FIQ entering at
  `lr=0x800c8758` / `spsr=0x20000013` (copyin loop, SVC/ARM), with sample
  count 267 vs diagnostic count 268 (handler faulted before sample update).
  Root cause identified: `__ARM_USER_PROTECT__` switches TTBR0 to the user
  page table inside copyin; the FIQ handler still used low identity-mapped
  peripheral VAs (GICC 0x12002000), so a timer FIQ during copyin took a
  data abort in FIQ mode, was redirected through `thread->recover`
  (0x800c8894) while still in FIQ mode, popped r4/r5/r6 from GICC_CTLR/PMR
  (`0xf`/`0xf0`/`2`), set r0=0xe and returned via `bx lr` to the copyin
  loop, producing the `ldm r0=0xe` FIQ-mode panic.  Run 68 maps GICD/GICC/
  GPTIMER0 into kernel high VAs with `ml_io_map` at first md strategy,
  updates `cpu_data+0x84`, and makes `exy_fiq` load the current `gpt0` VA
  into r10 each entry so all FIQ/IRQ peripheral accesses stay in TTBR1
  during user-protected copyin.  New `out/xnu-boot.img` sha256
  `08cc98c446ca552d23fbd9d4a4b95c8dfe9464a180a356e3279edcfe5f19fe3f`.

* Run 68 result (IMG_1184.MOV): FIQ high-VA fix worked; kernel reached
  userspace and stayed alive (no panic), but the console looped on
  `AppleKeyStore: operation failed (pid: 57 sel: 26 ret: e00002f0
  '-536870160')`.  Disassembly of AppleKeyStore shows selector 26 is the
  Device Lock user-client command (handler `0x80fa1d90`, shared with
  selector 27 Device UnLock).  It calls `0x80fa00a0` ->
  `device_state_transition` (`0x80fafbb0`), which looks up the supplied
  keybag/device-state handle in the global registry; the simplified
  software backend has no registry entry, so it returns -3, mapped to
  `kIOReturnNotReady`/0xe00002f0, and the daemon retries forever.
  Run 69 hooks `0x80fa1d90` to `exy_aks_device_lock` (returns success
  because the backend is permanently passcode-free/unlocked).  New
  `out/xnu-boot.img` sha256
  `eb84d91933fd9df3f9259e4cae9bee1a41be85ec2f8d708a8277dc3617fc083d`.

* Run 69 result (IMG_1186.HEIC): past HorizonSetup with launchd running,
  but early boot is dominated by `mediaserverd` Abort trap: 6 crash loops
  and `nsurlsessiond`/other sandbox mach-lookup denials.  Run 70 applies a
  reversible LaunchDaemons whitelist to `out/rootfs-j3.hfsx` (backup
  `out/rootfs-j3-run69.hfsx`): only 17 core/IPC/UI job plists + the jetsam
  properties data file stay enabled; 243 other active plists are renamed
  `*.plist.disabled` (244 including purplebuddy).  `tools/j3launchd.py`
  can apply/restore/enable/disable; plan and sandbox/IOKit sequence are in
  `docs/M3D-MINIMAL-LAUNCHD.md`.  Rootfs sparse diff is 777 4 KiB blocks
  (~3.2 MiB); rootfs sha256 starts `afac264ad0d74e3b`.  Kernel unchanged
  (Run 69 `out/xnu-boot.img`).

* Run 70 result (IMG_1190.HEIC + diag70.bin): the LaunchDaemons whitelist
  removed the mediaserverd/nsurlsessiond/sandbox flood.  HorizonSetup ran
  and mounted /private/var, launchd parsed SpringBoard/backboardd/keybagd/
  securityd/assertiond/powerd and stayed alive.  The lone trailing
  `launchd + 85529 ...: 0x3` line is a non-fatal `__os_assumes_log` from
  launchd's XPC path (`kpersona_pidinfo` -> ESRCH when the target process
  has no persona), not a panic.  The screen remains the kernel console
  because the DT fixup disables the `clcd` node, so backboardd has no
  IOMobileFramebuffer service to attach to.

* Run 71: display/framebuffer bring-up, adapted from m0xnu's proven
  AppleMobileCLCD hook layout (same n94 kernelcache): DT keeps `clcd`
  enabled; `mkxnu_j3.py` restores AppleCLCD/AppleMobileCLCD hardware
  vtable slots to IOMobileFramebuffer base methods and installs new
  `tools/xnushim_j3/disp.c` hooks (`exy_clcd_start`,
  `exy_clcd_start_hardware`, `exy_clcd_swap_begin`,
  `exy_clcd_verify_swap`, `exy_clcd_s278`, `exy_clcd_noop`).
  `exy_clcd_swap_begin` copies each IOSurface swap into the bootloader's
  fixed DISPC0 OSD framebuffer at 0x9eb74000; swap completion/VBL uses a
  60 Hz XNU thread_call timer (546 ticks at 32.768 kHz).  On first swap
  the FIQ status strip and moving heartbeat are disabled so they do not
  overwrite the UI.  New `out/xnu-boot.img` sha256
  `5cf31a2ef954b530998e27ecc3414bf9686fc87261bc289d7b0ed3c120da619e`;
  rootfs unchanged (Run 70 whitelist).

* Run 71 result (IMG_1194.HEIC): Apple logo displayed on black via
  IOMobileFramebuffer!  The overlay `FDISP swap=2 rows=1280` is visible
  over the frame, proving backboardd opened the framebuffer service and
  rendered through the DISPC0 backend (swap 2 was the last blit; later
  frames would have overwritten the debug text).  Next blocker: SpringBoard
  lock screen not taking over from backboardd's Apple-logo overlay.
* Run 72 diagnostic: rootfs (backup `out/rootfs-j3-run70.hfsx`) re-enables
  `com.apple.syslogd`, adds `/private/etc/asl/zz-console` to mirror ASL
  logs from SpringBoard/backboardd/keybagd/securityd/containermanagerd/lsd/
  installd/launchd to `/dev/console`, and sets Standard{Out,Error}Path to
  `/dev/console` on SpringBoard and backboardd plists.  Sparse diff: 100
  4 KiB blocks.  `disp.c` now prints FDISP swaps up to 16 to see whether
  SpringBoard is still swapping.  New kernel `out/xnu-boot.img` sha256
  `88cdf4bab122d5fdc19a0e5bac6e085bda1fec6fa3b28695b44aa47a40c0ac29`.

* Run 72 result (IMG_1195.HEIC): console-mirrored ASL logging printed
  `backboardd[15:272] PUIProgressWindow initWithOptions: 4 contextLevel:
  2999 appearance: 0`, then the CPU stalled in kernel SVC with IRQ masked
  (no FDISP swaps / no Apple logo).  The console-mirroring (syslogd writing
  ASL to /dev/console) is suspected of blocking backboardd logging; revert
  Standard{Out,Error}Path from SpringBoard/backboardd and log to a file.
* Run 73 diagnostic (rootfs only; kernel unchanged from Run 72 sha256
  `88cdf4bab122d5fdc19a0e5bac6e085bda1fec6fa3b28695b44aa47a40c0ac29`):
  remove Standard{Out,Error}Path keys, replace `/etc/asl/zz-console` with
  `/etc/asl/zz-debug` writing key daemon ASL logs to `/var/log/debug.log`;
  `com.apple.syslogd` stays enabled.  Rootfs backup remains
  `out/rootfs-j3-run70.hfsx`; sparse diff vs that backup is 164 4 KiB
  blocks.  After boot, pull the 1 GiB var image from userdata under TWRP to
  read `/log/debug.log`.

* Run 73 result (var73 debug.log): ASL-to-file module captured only
  syslogd's own startup/config notices; no SpringBoard/backboardd logs.
  Enabling syslogd correlated with hanging ~2 s after its startup (before
  Apple logo), so disable it again and use launchd Standard{Out,Error}Path
  files instead.  Inspection of var also showed `/private/var/Keychains`
  was created root:wheel 0755, leaving securityd (uid 64 `_securityd`)
  unable to create `/Library/Keychains/keychain-2.db`, and
  `/private/var/installd` similarly root:wheel instead of `_installd`
  (uid 33).  Run 74 fixes HorizonSetup `seed_var_skeleton()` to chown
  Keychains 64:64 and installd 33:33, updates HorizonSetup CDHash
  `7e582fb16fa863ec4e752dbcb95f641a04be0989`, disables syslogd, removes
  ASL debug modules, and sends backboardd/SpringBoard stdout/stderr to
  `/var/log/backboardd.log` and `/var/log/SpringBoard.log`.  New kernel
  `out/xnu-boot.img` sha256
  `e8f6a30fe7c3355e6a91c21cfabedce34082ea7b69ddc0617800e98db16b5fbd`;
  rootfs backup `out/rootfs-j3-run73.hfsx`, sparse diff 96 4 KiB blocks.

* Run 74 results (IMG_1200/1201 + var74): IMG_1200 still had Run 73
  rootfs/syslogd active; after flashing the Run 74 rootfs diff, IMG_1201
  shows SpringBoard/backboardd respawning (`Service only ran for 5/0
  seconds`) because `/private/var` was not mounted.  var74 confirms
  HorizonSetup never ran: `/private/var/Keychains` is still root:wheel and
  no `/var/log/{backboardd,SpringBoard}.log` was created.  Root cause is
  an AMFI trust-cache mismatch between old/new HorizonSetup CDHash across
  kernel/rootfs flashes.  Run 75 adds both CDHashes to the trust cache:
  old `a5c8c58a77e1524a051d71111a0d698efa474b2e` and new
  `7e582fb16fa863ec4e752dbcb95f641a04be0989`
  (`tools/iosbin/compat-trust-cache.txt`, Makefile).  New kernel
  `out/xnu-boot.img` sha256
  `18e272dc5de193ce86feb476918bb724183a27042516c6e20f782573cf13d4dd`;
  rootfs unchanged (Run 74 image).

* Run 75 result (IMG_1202): HorizonSetup now runs (time Pacific, /var
  mounted) but launchd reports `Service could not initialize: xpcproxy +
  9435 ...: 0xd` for both SpringBoard and backboardd.  Code 0xd is EACCES:
  StandardOutPath/ErrorPath pointed at `/var/log/*.log`, owned root 0755,
  but xpcproxy opens them as the job user `mobile` (uid 501).  Run 76
  moves the two log paths to `/var/mobile/Library/Logs/{backboardd,
  SpringBoard}.log` (directory owned 501:501).  Kernel unchanged (Run 75
  `out/xnu-boot.img` sha256
  `18e272dc5de193ce86feb476918bb724183a27042516c6e20f782573cf13d4dd`);
  rootfs backup `out/rootfs-j3-run74.hfsx`, sparse diff 44 4 KiB blocks.

* Run 76 result (IMG_1203 + var76): Apple logo/FDISP swap=2 restored;
  backboardd log shows display 720x1280, Apple-logo overlay loaded, but
  SpringBoard.log is empty and SpringBoard created no files (stuck early).
  Re-enable `com.apple.mobile.lockdown` (SBLockdownManager/SBUserAgent
  connect to lockdown at startup) and `com.apple.mediaserverd` (SpringBoard
  audio/media controller connects at startup) — both were present in the
  pre-whitelist Run 68 process list.  Run 77: rootfs backup
  `out/rootfs-j3-run76.hfsx`, sparse diff 71 4 KiB blocks; kernel unchanged
  (Run 75 `18e272dc...`).

* Run 77 result (IMG_1204 + var77 + diag77): lockdownd starts and
  initializes (data_ark/activation/keypair work).  mediaserverd starts but
  aborts (SIGABRT, abort trap 6); launchd then hits `launchd + 134215 ...
  0x5` and a host-level EXC_CORPSE_NOTIFY, stopping the system before
  SpringBoard can take over.  Run 78 disables mediaserverd again (keep
  lockdownd enabled).  Rootfs backup `out/rootfs-j3-run77.hfsx`, sparse
  diff 63 4 KiB blocks; kernel unchanged (Run 75 `18e272dc...`).
* Run 79 (stable minimal graphical boot baseline; rootfs only, kernel
  unchanged Run 75 `18e272dc5de193ce86feb476918bb724183a27042516c6e20f782573cf13d4dd`):
  Lock the whitelist to 19 job plists + non-service
  `com.apple.jetsamproperties.N94.plist` (242 job plists disabled).  Enabled
  `com.apple.configd` (SpringBoard SystemConfiguration/Wi-Fi state IPC) and
  kept `com.apple.mobile.lockdown` enabled; `com.apple.mediaserverd` and all
  media/audio/network/cloud/diagnostic/location/setup daemons stay disabled.
  `tools/j3launchd.py` KEEP updated to match this baseline.  Rootfs backup
  `out/rootfs-j3-run78.hfsx`; sparse diff vs last flashed Run 77 is 122
  4 KiB blocks in 8 runs (~488 KiB).  Exact enabled job list:
  SpringBoard, backboardd, notifyd, cfprefsd.xpc.daemon,
  distnoted.xpc.daemon, configd, lsd, mobilegestalt.xpc, mobile.keybagd,
  mobile.lockdown, securityd, containermanagerd, mobile.installd,
  assertiond, powerd, tccd, UIKit.pasteboardd, TextInput.kbd,
  security.swcagent.


* Run 79 result (IMG_1204/var79/diag79): minimal baseline boots to Apple
  logo with `FDISP swap=1/2 rows=1280` and **no** launchd assertion,
  `EXC_RESOURCE`, or `mediaserverd` abort in the console snapshot.  var79
  diff vs var77 shows no new crash reports and no new SpringBoard files;
  `SpringBoard.log` stays 0 bytes.  `backboardd` ran (two boots) and loaded
  the Apple-logo overlay; `configd` initialized SystemConfiguration prefs;
  `lockdownd` runs but its log stops at keypair storage.  Next blocker is
  whether SpringBoard is running/blocked; Run 80 adds temporary diagnostic
  LaunchDaemon `com.j3.psdump.plist` (`/bin/ps` every 10 s to
  `/var/log/j3ps.log`, template `tools/com.j3.psdump.plist`).  Rootfs-only:
  backup `out/rootfs-j3-run79.hfsx`, sparse diff 68 4 KiB blocks / 8 runs;
  kernel unchanged (Run 75 `18e272dc...`).

* Run 80 result (IMG_1207 + var80 + diag80): launchd rejected the new
  diagnostic plist with `Caller specified a plist with bad
  ownership/permissions: path = /System/Library/LaunchDaemons/
  com.j3.psdump.plist` — the host-created file was 501:20, not root:0.
  No `j3ps.log` was produced.  Console also shows the known non-fatal
  launchd `+85529 ... 0x3` assume lines printed over the Apple-logo frame;
  no fatal assertion.  Run 81 fixes the plist ownership by reusing the
  root-owned inode of `bootps.plist.disabled` (content saved to
  `/tmp/bootps.plist.disabled.orig` for restoration) and overwrites it with
  the psdump plist, so launchd accepts it.  Rootfs-only: backup
  `out/rootfs-j3-run80.hfsx`, sparse diff 98 4 KiB blocks / 16 runs;
  kernel unchanged (Run 75 `18e272dc...`).

* Run 81 result (var81 + diag81): **SpringBoard.log is now non-zero** —
  SpringBoard started and loaded its 13 FB/SB loggers (02:48:43..45) before
  going quiet.  `backboardd` also runs and logs `SUPER BAD no
  multitouchHIDService` / `Couldn't find the digitizer HID service` (expected;
  touch driver not implemented), starts monitoring `com.apple.springboard`
  (02:48:40..41), and logs `Migration complete ... (Elapsed time: 5.00
  seconds)` (02:48:44).  No new crash reports and no fatal assertion.  The
  psdump job was accepted (owner 0:0) but launchd denied execution:
  `com.j3.psdump: This daemon is not allowed to execute.` because iOS 9
  launchd consults `ExecuteAllowed` for the job label in
  `com.apple.jetsamproperties.N94.plist` (only stock daemon labels/flags are
  present).  Run 82 adds `Version4/Daemon/Default/com.j3.psdump =
  {ExecuteAllowed: True}` to that jetsam plist (ownership 0:0 preserved).
  Rootfs-only: backup `out/rootfs-j3-run81.hfsx`, sparse diff 47 4 KiB
  blocks / 14 runs; kernel unchanged (Run 75 `18e272dc...`).

* Run 82 result (var82 + diag82): psdump was accepted by launchd (no
  ownership/ExecuteAllowed denial in console) but produced no
  `/var/log/j3ps.log`.  `SpringBoard.log` stayed unchanged at 1148 bytes and
  the new `backboardd` log block stopped after loading the Apple logo
  (02:48:25..26); `lockdownd` stopped at 02:48:37, i.e. before Backboardd's
  HID/monitoring lines (02:48:39..41) and SpringBoard's logger lines
  (02:48:43..45) seen in Run 81.  Likely the `/bin/ps` diagnostic job stalled
  launchd/system before SpringBoard or the boot was cut short; remove the
  diagnostic job instead of relying on `/bin/ps`.  Run 83 reverts rootfs to
  the Run 79 baseline (removes `com.j3.psdump`, restores
  `bootps.plist.disabled` and original jetsam plist) and edits the var image
  (`var83.img` from `var82.img`) to enable SpringBoard's loggers
  (`SBLogging`, `SBVisibleWorkspaceLogs`, `FBLoggingTypes =
  [default, workspace]`, SBIcon/SBAlarm/SBBanner/SBSound/SBSoftwareUpdate/
  SBUserSession logging) and truncate `SpringBoard.log`/`backboardd.log` for
  a clean capture.  Rootfs backup `out/rootfs-j3-run82.hfsx`, sparse diff
  245 4 KiB blocks / 26 runs; var diff 10 4 KiB blocks / 7 runs; kernel
  unchanged (Run 75 `18e272dc...`).

* Run 83 result (var83boot + diag83): the SpringBoard logging preference
  changes (`SBLogging` etc.) caused SpringBoard.log to remain 0 bytes (it
  did not reach the logger lines seen in Run 81), and `backboardd` stopped
  after `Now monitoring "com.apple.springboard"` (02:48:34), without the
  `Migration complete` line.  Console shows launchd `+85529 ... 0x3` assume
  lines at 02:48:34/49/50; no new crash reports.  Likely the logging prefs
  stalled/aborted SpringBoard before logger output or altered startup.
  Run 84 reverts SpringBoard prefs in var to the original keys and
  truncates both logs again; rootfs reuses three stock ExecuteAllowed
  daemon labels (`com.apple.hangreporter`, `com.apple.diagnosticd`,
  `com.apple.ReportCrash.StackShot`) as temporary diagnostics running
  `/usr/bin/taskinfo --threads --dq SpringBoard|backboardd` and
  `/usr/sbin/spindump SpringBoard 1 10 -stdout` every 25 s into
  `/var/log/j3task_sb.log`, `j3task_bb.log`, `j3sb.spindump.txt` (POSIXSpawnType
  Interactive, root-owned inodes).  Rootfs backup `out/rootfs-j3-run83.hfsx`,
  diff 106 4 KiB blocks / 19 runs; var diff 11 blocks / 8 runs; kernel
  unchanged (Run 75 `18e272dc...`).

* Run 84 result (var84boot + diag84): **exact SpringBoard blocker
  identified** via spindump/taskinfo.  SpringBoard PID 10 stays alive; after
  initial dyld/objc loading its main thread (0x109) is blocked in a
  synchronous XPC stack `SpringBoard -> FrontBoard application-library
  initialization -> MobileCoreServices -> libxpc -> mach_msg_trap`
  (`FrontBoard +74603 -> MobileCoreServices +70413/+68909/+223139/+38711`).
  `lsd` PID 25 is alive and its worker thread is blocked in
  `MobileCoreServices -> MobileInstallation -> XPC -> installd`; `installd`
  PID 9 is running app/container enumeration (`Fetch installed apps
  requested by lsd (pid 25)`; bundle/container scan still progressing).  This
  is not a missing service: all of SpringBoard, lsd, installd, backboardd
  are alive; SpringBoard is waiting on lsd/installd first-boot app-library
  scan on the single CPU.  `backboardd` completed migration (02:48:39),
  missing multitouch HID remains nonfatal, and diag shows `FDISP swap=3/4`.
  Run 85 removes the temporary taskinfo/spindump jobs (restores Run 83
  19-job rootfs baseline) so the CPU is free, then boots and waits longer
  for lsd/installd to finish.  Rootfs backup `out/rootfs-j3-run84.hfsx`,
  diff vs baseline ~106 blocks; kernel unchanged (Run 75 `18e272dc...`).

* Run 85 / watchdog finding: the device auto-reboots to the Samsung logo
  roughly 2 minutes after the Apple logo; this matches the SC9830 hardware
  watchdog margin (`WDT_MARGIN_S = 120` in `shim_hw.c`) and explains the
  earlier multiple backboardd/logger instances seen in single pulled var
  images (the board had silently WDT-reset and rebooted again).  Run 86
  raises the shim watchdog margin to 3600 s (1 h), records a `wdt_feeds`
  counter in diag word 49 so we can verify feeding, and removes one
  nonessential early console print to stay inside the 3.8 KiB core-shim
  budget.  New `out/xnu-boot.img` sha256
  `034ef9a4343f11a56224da53acb4e17c4acb68f73a9e48189fbb353f1060c5c7`
  (old kernel backed up as `out/xnu-boot-run75.img`); rootfs/var unchanged
  from Run 85 baseline.

* Run 86 result (var86 + diag86): the 3600 s watchdog margin prevented any
  reset; device stayed on Apple logo for 10 min.  var86 shows 3 boots since
  the last pull (the earlier auto-reset loop plus the final stuck boot), all
  stopping after lockdownd keypair (`_store_keypair`) with no new installd
  fetch log, no SpringBoard logger output, and backboardd stopping after the
  Apple-logo image load (log buffering/progress stopped).  diag86 `wdt_feeds`
  word 49 = 170 at the last disk-I/O snapshot; diag sequence stopped at
  timer ~118.8 s, i.e. no eMMC I/O after ~119 s.  This is either a kernel
  idle/timer deadlock or the same `SpringBoard -> lsd -> installd` user-space
  wait with no periodic timers left to generate disk I/O.  Run 87 restores
  diagnostics on the 19-job rootfs (repurposes `com.apple.hangreporter`,
  `com.apple.diagnosticd`, `com.apple.ReportCrash.SafetyNet`,
  `com.apple.ReportCrash.DirectoryService`, `com.apple.ReportCrash.StackShot`
  for taskinfo SpringBoard/backboardd/lsd/installd + spindump SpringBoard
  every 40 s) and truncates var logs in `var87.img` (from `var86.img`).
  Rootfs backup `out/rootfs-j3-run86.hfsx`, diff 134 4 KiB blocks / 20 runs;
  var diff 8 blocks / 5 runs; kernel unchanged (Run 86
  `034ef9a4343f11a56224da53acb4e17c4acb68f73a9e48189fbb353f1060c5c7`).

* Run 87 result (var87boot + diag87): the single spindump report captured
  the exact wait chain before freeze: SpringBoard PID10 main thread 0x10c
  blocked in `FrontBoard -> BackBoardServices -> BaseBoard -> mach_msg_trap`;
  backboardd PID12 main thread 0x10e blocked in
  `BaseBoard -> libsystem_containermanager -> mach_msg_trap` waiting on
  containermanagerd; containermanagerd PID22 main thread 0x147 is active/spinning
  in `rebootContainerManagerCleanup -> _cleanupOrphanedDataForUser:containerClass:
  -> itemDoesNotExistAtURL: -> lstat64` (libsystem_kernel +0x23d8, syscall 340),
  60/85 samples in kernel, 50 running.  No lsd/installd spawned yet; only one
  diagnostic cycle ran before system stopped making progress (no reset due
  3600 s watchdog margin).  Run 88 patches containermanagerd's
  `_cleanupOrphanedDataForUser:containerClass:` entry (file offset 0x1a138)
  to `bx lr` (skip orphan cleanup), re-signs with original entitlements via
  tools/codesign.py (CDHash
  `c394bc89be53e722b9035c8462f4a2172123d007`), adds that CDHash to
  `tools/iosbin/compat-trust-cache.txt`, and rebuilds kernel with the new
  trust-cache node.  Rootfs backup `out/rootfs-j3-run87.hfsx`; rootfs diff
  129 4 KiB blocks / 7 runs; new kernel `out/xnu-boot.img` sha256
  `9f5b7521f655dec7a10a8237ccf84e83d7792e4a31374acc774a1f4e80fa3382`
  (old Run86 backed up as `out/xnu-boot-run86.img`).  Diagnostics remain
  active in the rootfs; var unchanged.

* Run 88 result (var88 + diag88): containermanagerd patch took effect —
  `_cleanupOrphanedDataForUser`/`lstat64` loop is gone from the spindump
  stack.  The first report (SpringBoard PID14) still shows SpringBoard main
  thread 0x10f blocked in `FrontBoard -> BackBoardServices -> BaseBoard ->
  mach_msg_trap`, backboardd PID16 main thread 0x111 blocked in
  `BaseBoard -> libsystem_containermanager -> mach_msg_trap` waiting on
  containermanagerd PID26, and containermanagerd now in
  `rebootContainerManagerSetup -> MCMMigrationStatus init`
  (`containermanagerd +0x279a0`) with notify/ASL startup threads active
  instead of the orphan-cleanup lstat64 loop.  System still stopped after
  the first diagnostic cycle (~02:48:34); no lsd/installd yet, SpringBoard.log
  0 bytes, backboardd only Apple-logo lines (buffered), FDISP swaps 3/4/5
  observed in diag.  Run 89 keeps the patched rootfs, shortens all
  diagnostics to 10 s, and adds taskinfo for containermanagerd
  (`com.apple.ReportCrash.Jetsam`, `/var/log/j3task_cm.log`) to catch the
  exact freeze state.  Rootfs-only: backup `out/rootfs-j3-run88.hfsx`,
  diff 53 4 KiB blocks / 14 runs; kernel unchanged (Run 88
  `9f5b7521f655dec7a10a8237ccf84e83d7792e4a31374acc774a1f4e80fa3382`).

* Run 89 result (var89 + diag89): containermanagerd setup completed and
  lsd/installd/assertiond/datamigrator launch; backboardd reached HID/monitor
  (`Now monitoring com.apple.springboard`, 02:48:46); taskinfo shows
  SpringBoard PID14 running until ~54 s then waiting.  Latest spindump
  (`SpringBoard_14.6`, 02:49:08) shows SpringBoard main thread 0x114 blocked
  in `FrontBoard -> SpringBoard(+0xcf853..+0xddaa5) -> liblockdown.dylib ->
  libsystem_kernel recvfrom` waiting on lockdownd socket; lockdownd PID12 main
  thread 0x112 waits in pthread_join for thread 0x13b busy in
  `Security -> libcorecrypto` (device keypair generation).  This is the next
  blocker: SpringBoard waits for lockdownd activation check while lockdownd
  spends ~1 min in software RSA keygen; heavy 10 s diagnostics were adding
  CPU contention and appear to have stalled at ~02:49:10.  Run 90 disables
  all temporary diagnostic jobs again (keeps patched containermanagerd),
  leaving the clean 19-service baseline so keygen can finish, then waits
  several minutes for layout.  Rootfs backup `out/rootfs-j3-run89.hfsx`,
  diff 53 4 KiB blocks / 14 runs; kernel unchanged (Run 88 `9f5b7521...`),
  var unchanged.

* Run 90 result (var90 + diag90): the clean 19-service baseline allowed
  lockdownd keypair generation to finish (`_check_keypair` 02:48:27 ->
  `_store_keypair: SecItemDelete secResult -25300` 02:48:53), and the key
  was actually inserted into the keychain: `Keychains/keychain-2.db-wal`
  grew by ~61 KiB and gained key rowid 13 (`lockdown-identities`, AKSW
  wrapped) plus the existing genp `dk` row (sqlite integrity ok).  However
  the system then went completely silent at ~02:48:54 (no further log
  writes; two boots occurred after the var89 pull, final boot used
  lockdownd PID12 / SpringBoard PID14 / backboardd PID16).  SpringBoard.log
  is non-empty for the first time (13 logger-loaded lines), backboardd
  reached HID/monitor + XPC Connection invalid, containermanagerd completed
  first-boot init; device still shows Apple logo (photo IMG_1213 shows
  horizontal framebuffer artifacts across the white logo).  var90 was
  identical to var89 except the new boot logs plus Keychains db/wal/shm and
  Accessibility plist, so the next blocker is at/after the keypair store
  (lockdownd never logged `checking after storing` / pair-record cleanup).
  Run 91 keeps the clean baseline + patched containermanagerd and re-enables
  ONLY the single lightweight `com.apple.ReportCrash.StackShot` spindump
  job (10 s interval) to capture all-process stacks at the new freeze point;
  all other diagnostics remain disabled.  Rootfs backup
  `out/rootfs-j3-run90.hfsx`, diff 24 4 KiB blocks / 12 runs; kernel
  unchanged (Run 88 `9f5b7521f655dec7a10a8237ccf84e83d7792e4a31374acc774a1f4e80fa3382`),
  var unchanged.

* Run 91 result (var91 + diag91): the 10 s spindump job sampled only early
  startup (14.7 at 02:48:02 in dyld; 14.8 at 02:48:23 loading libxml2/ITMLKit/
  MediaLibraryCore) and its next report (14.9) was 0 bytes because it was
  still generating when the system silenced at 02:49:01; spindump on the
  single CPU also starved SpringBoard/backboardd (no new SpringBoard log
  lines, backboardd stopped at the logo image load).  The keychain DB WAL
  grew by 29 frames (1,705,712 -> 1,825,192 B) and replaced key rowid 13 with
  rowid 14 (`lockdown-identities`, cdat 02:49:01); lockdownd again stopped
  immediately after `_store_keypair: SecItemDelete secResult -25300`
  (02:49:01), never logging `checking after storing`.  Disassembly of
  lockdownd shows `_pairing_keypair_worker` at 0x15268 calls
  `lockcrypto_genenerate_keypair` (VA 0x12638), which deletes the old key,
  runs `SecKeyGeneratePair`, calls `_store_keypair` (SecItemDelete +
  SecItemAdd), posts `com.apple.mobile.lockdown.BonjourServiceChanged`, then
  verifies with `SecItemCopyMatching`.  Run 92 patches the boot call at VA
  0x15268 (file offset 0x11268) from `bl 0x12638` to `movs r0,#0; nop` so
  lockdownd proceeds with the existing stored keypair (rowid 14) instead of
  regenerating/re-storing it every boot; re-signed with original
  entitlements and identifier `com.apple.lockdownd` (CDHash
  `2c45a2fb14676f3a9d85f2e0c0185feee3fb4ada`), added to
  `tools/iosbin/compat-trust-cache.txt`, and kernel rebuilt (sha256
  `e6da18843b76e2cc603f129269edda2d273566de0e834313ef90917ff692710e`;
  Run 88/90/91 kernel backed up as `out/xnu-boot-run91.img`).  To avoid
  spindump CPU contention, Run 92 replaces the spindump job with six
  lightweight 3 s `taskinfo --threads --dq` jobs for lockdownd, securityd,
  SpringBoard, backboardd, lsd and installd.  Rootfs backup
  `out/rootfs-j3-run91.hfsx`, sparse diff 51 4 KiB blocks / 17 runs; var
  unchanged.

* Run 92 result (var92 + diag92): the lockdownd patch worked as intended.
  Lockdownd no longer regenerated/stored the keypair; it logged through
  `_pairing_keypair_worker: destroying old pair records`,
  `data_ark_remove_extended`, `migrateChaperoneValues`, `ping_configd`,
  `notify_configd`, `allow_usb_on_bus`, `MAEGate_GetActivationState` and
  `__notification_worker_block_invoke_3` by 02:48:28 (80-line startup
  section vs 43 lines in Run 90/91).  The keychain WAL was not rewritten
  this boot; only `Keychains/keychain-2.db-shm` changed at 02:48:29.
  Lockdownd then went quiet and the system stopped making progress around
  02:48:29-30 (diag92 timer 110.6 s, matching the ~30 s saved by skipping
  keygen; backboardd log stopped at the apple-logo image load 02:48:27;
  SpringBoard/backboardd/lockdownd taskinfo snapshots last wrote at
  02:48:23, showing SpringBoard main thread waiting, backboardd waiting,
  lockdownd main+ARSupportQueue running).  So the keypair-store stop is
  gone; the next blocker is at/just after lockdownd startup completion,
  coincident with a keychain shm access at 02:48:29 (probably SpringBoard
  resuming and querying securityd/keychain or the next FrontBoard/lsd
  dependency).  The six 3 s taskinfo jobs were too coarse (launchd respawn
  throttled them to ~10 s) and added contention.  Run 93 keeps the patched
  lockdownd and switches to targeted lightweight diagnostics: a
  `spindump lockdownd 1 200 -wait -onlyTarget -proc SpringBoard -proc
  backboardd` job every 2 s (ThrottleInterval 1), `taskinfo --threads --dq
  lockdownd` every 2 s, and `/bin/ps -A -o pid,stat,command` every 1 s
  (other taskinfo jobs disabled).  Rootfs backup
  `out/rootfs-j3-run92.hfsx`, diff 32 4 KiB blocks / 12 runs; kernel
  unchanged (Run 92 `e6da1884...`), var unchanged.

* Run 93 result (var93 + diag93): high-rate ps/taskinfo/spindump worked and
  pinpointed the next blocker.  `/bin/ps` snapshots (42) continued to
  02:48:35; securityd PID88 appeared at ~02:48:30, containermanagerd PID86
  and MobileGestaltHelper PID83 were present, while `xpcproxy
  com.apple.mobile.installd` (PID13) was still pending (lsd/installd not
  launched yet).  Targeted spindump `lockdownd_12.6` (02:48:30) shows
  lockdownd main thread blocked in the Security framework XPC path
  (`lockdownd -> Security + 170373 ... + 105913 -> libxpc + 22067 ->
  libdispatch -> mach_msg_trap`), i.e. waiting for a securityd/keychain
  reply; SpringBoard main thread is blocked in
  `FrontBoard -> BackBoardServices -> BaseBoard -> libdispatch -> mach_msg`,
  and backboardd main is busy in ProgressUI drawing the Apple logo plus a
  containermanagerd XPC wait.  Lockdownd's latest log section (70 lines)
  ends at 02:48:36 at `notify_configd: we've pinged configd - usb is now
  up`; the next spindump file `lockdownd_12.7` is 0 bytes and ps stops at
  02:48:35, so the system silences at ~02:48:36 while lockdownd is waiting
  on securityd, coincident with securityd touching the keychain DB
  (`keychain-2.db`/`-shm` mtime 02:48:36).  This is the next blocker:
  securityd/keychain access.  Run 94 targets diagnostics at securityd:
  `spindump securityd 1 400 -wait -onlyTarget -proc lockdownd` every 1 s
  (ThrottleInterval 1), `taskinfo --threads --dq securityd` every 2 s, and
  `/bin/ps` every 1 s; other diagnostics remain disabled.  Rootfs backup
  `out/rootfs-j3-run93.hfsx`, diff 29 4 KiB blocks / 11 runs; kernel
  unchanged (Run 92 `e6da1884...`), var unchanged.

* Run 94 result (var94 + diag94): `securityd` was captured.  Targeted
  spindump `securityd_82.spindump.txt` at 02:48:27 shows securityd PID82
  running its keychain DB work on the `/Library/Keychains/keychain-2.db`
  dispatch queue: an active thread (`0x18a`, 0.178 s CPU) in
  `securityd + 0x87965? -> libsqlite3.dylib + 2071 -> libsqlite3 + 7449 ->
  libdispatch -> libsqlite3 + 395908 (running)` plus an ASL/logging stack.
  `taskinfo` for securityd shows the keychain queue thread `0x18a` first
  RUNNING (17% CPU) then WAITING; `/bin/ps` ran 82 snapshots through
  02:48:32 (securityd PID82, installd PID13, containermanagerd PID78,
  distnoted PID88, spindump PID18 all present, lockdownd eventually `Ss`).
  lockdownd's log section ends at 02:48:31 at `notify_configd: we've
  already told you that: eusb = 1, eremconn: 1`; keychain-2.db and -wal
  content is unchanged vs Run 93, but `keychain-2.db-shm` mtime updates at
  02:48:33, and the second spindump starts but never writes a report; the
  system silences at ~02:48:33 while lockdownd is waiting on securityd and
  securityd is inside the keychain SQLite path.  So the next blocker is
  securityd's SQLite/keychain DB operation (likely a kernel/HFS stall or
  WAL/shm handling).  Run 95 reduces diagnostics to a single fast
  `spindump securityd 1 1000 -wait -onlyTarget` job every 1 s
  (ThrottleInterval 1), `taskinfo --threads --dq securityd` every 1 s, and
  `/bin/ps` every 1 s, to capture securityd's exact blocked leaf stack right
  before the 02:48:33 stop.  Rootfs backup `out/rootfs-j3-run94.hfsx`,
  diff 28 4 KiB blocks / 11 runs; kernel unchanged (Run 92 `e6da1884...`),
  var unchanged.

* Run 95 result (var95 + diag95): two boots were captured.  The `ps` log
  segments show both boots reaching securityd late (PID98 in boot 1, PID100
  in boot 2) and stopping around 02:48:31-33.  The fast spindump
  `securityd_98` (02:48:29) caught that process starting up (main thread in
  dyld/dlopen; another thread in securityd +0xaa690), and `taskinfo`
  captured the next securityd PID100 with its
  `/Library/Keychains/keychain-2.db` queue thread RUNNING at 32% CPU just
  before the freeze; the following `securityd_100` spindump is 0 bytes.
  Inspection of `keychain-2.db` without its WAL shows it is only a 4096-byte
  file with no tables: the entire keychain schema/data lives in the stale
  1,825,192-byte `keychain-2.db-wal` (443 frames) plus `-shm`, which
  securityd's SQLite path must recover/access.  Run 96 tests this directly:
  a sparse `userdata` update (`var95.img` -> `var96var.img`, 10 4 KiB blocks)
  deletes `Keychains/keychain-2.db`, `-wal` and `-shm` (directory stays
  64:64/0755) so securityd creates a fresh keychain DB, and the rootfs
  diagnostics switch back to the proven targeted spindump on lockdownd +
  SpringBoard + backboardd (`1 200`, every 2 s), taskinfo lockdownd, and
  `/bin/ps` every 1 s to catch the next blocker after securityd.  Rootfs
  backup `out/rootfs-j3-run95.hfsx`, diff 31 4 KiB blocks / 14 runs; kernel
  unchanged (Run 92 `e6da1884...`).

* Run 96 result (var96 + diag96): clearing the stale keychain DB/WAL/shm
  fixed the securityd SQLite stop.  securityd recreated a fresh keychain DB
  with the expected schema (`genp`, `keys`, `inet`, `cert`, `tversion`,
  `sqlite_sequence`; empty `genp`/`keys`, `tversion=9`; 164,832-byte WAL)
  and the system no longer wedged in securityd keychain access.  However the
  Run 92 lockdownd patch (skip boot keypair generation) now caused a real
  crash: with the keychain empty, lockdownd PID8 logged
  `_check_keypair: didn't retrieve the key: -25300`, migration attempt
  (no PEM), and `_pairing_keypair_worker: destroying old pair records`, then
  launchd reported `com.apple.mobile.lockdown.8 Service exited due to signal:
  Segmentation fault: 11` at 02:48:28.  Launchd respawned lockdownd PID90
  at 02:48:30 (it logged 63 lines of startup), but the final ps snapshot at
  02:48:30 still showed lockdownd running while the system went silent
  shortly afterward.  The patched skip-keygen path is only safe when a
  valid keypair already exists; on a fresh keychain lockdownd must generate
  and store the keypair.  Run 97 restores the stock unmodified lockdownd
  (sha1 `daef94366e820d9b23ad26328b3ee8ff6ee03a47`, original CDHash
  `f982a3d48d41960edb05a8feb07345f98fc8dcfd`), which the existing boot
  trust/cs configuration already allowed before Run 92, so it can generate
  and store the missing keypair into the fresh DB.  Diagnostics remain the
  targeted spindump on lockdownd + SpringBoard + backboardd, taskinfo
  lockdownd and `/bin/ps`.  Rootfs backup `out/rootfs-j3-run96.hfsx`,
  diff 23 4 KiB blocks / 10 runs; kernel unchanged (Run 92 `e6da1884...`),
  var unchanged from Run 96.

* Run 97 result (var97 + diag97): stock lockdownd generated and stored the
  missing keypair into the fresh keychain DB successfully at 02:49:00
  (`lockcrypto_genenerate_keypair: checking after storing: 1`, key row
  inserted; WAL grew to 370,832 B with valid schema/data).  lsd PID113 and
  com.apple.datamigrator PID117 were now running (`ps`), SpringBoard PID14
  was waiting in FrontBoard -> liblockdown recvfrom on lockdownd, and
  backboardd reached `Now monitoring com.apple.springboard` (02:48:45).
  Lockdownd then began a second boot keypair generation (worker thread in
  libcorecrypto at 02:49:07) and at 02:49:11 logged a second
  `_store_keypair: SecItemDelete`; the system went silent at ~02:49:12
  immediately after the second keychain store (WAL/shm mtime 02:49:12,
  diag timer 151.9 s, ps stops at 02:49:11).  The keychain now has a valid
  stored keypair (rowid 2, cdat 02:49:11) so the Run 92 skip-keygen
  lockdownd patch is safe again and avoids the second redundant
  regeneration/store.  Run 98 replaces lockdownd with the Run 92 patched
  binary (sha1 `a23f50d9...`, CDHash `2c45a2fb...`, already in the kernel
  trust cache) while keeping the fresh keychain DB/keypair and the
  lockdownd/SpringBoard/backboardd diagnostics.  Rootfs backup
  `out/rootfs-j3-run97.hfsx`, diff 17 4 KiB blocks / 9 runs; kernel
  unchanged (Run 92 `e6da1884...`), var unchanged from Run 97.

* Run 98 result (var98 + diag98): the patched skip-keygen lockdownd worked
  with the existing keypair and did not crash.  At 02:48:19 Spindump
  `lockdownd_12.28` shows SpringBoard main thread now out of liblockdown and
  running in `SpringBoard + 0x1080ed -> UIKit + 2924500` (UIKit startup),
  backboardd main in `QuartzCore` rendering, and lockdownd main in CFRunLoop
  with its startup queue loading a bundle via dyld/Foundation.  The system
  progressed to ~02:48:32; `ps` shows securityd PID90 and containermanagerd
  PID89 launched at the end, then everything stops with keychain
  `-shm` mtime 02:48:33 and no WAL change.  This matches securityd hanging
  when opening/recovering the existing 370,832-byte WAL left by the Run 97
  freeze (the main DB was still the 4,096-byte empty-schema page; all
  schema/keypair data lived in the WAL).  Run 99 checkpoints the keychain
  database on the host (`PRAGMA wal_checkpoint(TRUNCATE)`): the main
  `keychain-2.db` becomes 163,840 bytes containing the schema + keypair
  (1 genp, 1 keys row, integrity ok), and `-wal`/`-shm` are removed; written
  in place preserving 64:64/0600.  Sparse `userdata` update `var98.img` ->
  `var99var.img`, 48 4 KiB blocks / 7 runs.  Rootfs (patched lockdownd +
  lockdownd/SpringBoard/backboardd diagnostics) and kernel unchanged.

* Run 99 result (var99 + diag99): the checkpointed keychain main DB
  (163,840 B with keypair/schema) was preserved, and securityd/SQLite
  created a 0-byte `keychain-2.db-wal` plus fresh `-shm` (mtime 02:48:33),
  but the system still silenced around 02:48:30-33 on multiple boots.
  Lockdownd (patched skip-keygen) again stopped around
  `resetPairingState`/`_pairing_keypair_worker` before replying to
  SpringBoard; one boot progressed to `__check_on_identity_block_invoke`
  with securityd PID88 present, then froze.  SpringBoard.log gained no new
  lines; keychain `-shm`/WAL open activity still coincides with the stop,
  so the securityd keychain-open path remains the blocker (checkpointing
  the DB did not remove it).  Run 100 targets diagnostics specifically at
  securityd + lockdownd: fast `spindump securityd 1 1000 -wait -onlyTarget
  -proc lockdownd` every 1 s, `taskinfo securityd` every 2 s,
  `taskinfo lockdownd` every 2 s, and `/bin/ps` every 1 s.  Rootfs backup
  `out/rootfs-j3-run99.hfsx`, diff 34 4 KiB blocks / 12 runs; kernel and
  var unchanged from Run 99.

* Run 100 result (var100 + diag100): the targeted securityd spindump
  (`securityd_107.spindump.txt`, 02:48:31) shows securityd PID107 was not
  deadlocked in the keychain open path.  Its
  `/Library/Keychains/keychain-2.db` dispatch-queue thread was actively
  running SQLite's one-time guarded-file API bootstrap:
  `securityd DB open -> libsqlite3 + 0x817 -> +0x1d18 -> libdispatch
  dispatch_once -> libsqlite3 + 0x60a84`, which loads
  `/usr/lib/libSystem.dylib` and resolves `guarded_open_dprotected_np`,
  `guarded_open_np`, `guarded_close_np`, `guarded_pwrite_np` and
  `guarded_write_np`.  taskinfo showed that keychain queue thread RUNNING
  at 9-13% CPU at runtime 2 s, then WAITING with the queue drained by
  runtime 5 s.  Lockdownd PID12 then advanced well past the Run 99
  `resetPairingState` stop: 02:48:33 `_pairing_keypair_worker: destroying
  old pair records`, 02:48:34 `data_ark_remove_extended`, 02:48:35
  `__rollme_block_invoke`, `migrateChaperoneValues`/configd notification,
  `__check_on_identity_block_invoke: identity check`, then 02:48:36
  `MAEGate_GetActivationState: function entry`; the following
  `no activation state yet` line never appeared and SpringBoard.log gained
  no new lines.  All launchd diagnostics stop at 02:48:36 (ps snapshot 422,
  lockdownd taskinfo runtime 65 s, next spindump interrupted), keychain
  `-shm` mtime 02:48:36, WAL stays 0 B; diag100 shows timer 117.0 s with no
  restarts/exceptions, and no new CrashReporter files were created in Run
  100 (the old securityd SQL-corruption IPS files pre-existed in var98/99).
  So the checkpointed keychain DB fixed the securityd/keychain open wait;
  the new stop is at lockdownd's identity check into
  MobileActivation.framework.  `lockdownd` wraps `_MAEGetActivationState`
  (`MAEGate_GetActivationState` tail-calls the framework's `MadGate` XPC
  path to `com.apple.mobileactivationd.lockdown`), and that stock daemon is
  currently disabled in the rootfs (`com.apple.mobileactivationd.plist.disabled`)
  and in HorizonSetup's per-boot `/private/var/db/com.apple.xpc.launchd/disabled.plist`.
  Earlier boots returned `no activation state yet` from this call
  immediately; Run 100 stops at the wrapper entry before that reply.  Run
  101 enables the real stock `com.apple.mobileactivationd` (adding a 20th
  on-demand service, directly justified by the identity-check call) without
  changing the trust-cached HorizonSetup/kernel: the rootfs renames the
  plist back to `.plist`, adds an empty `/private/etc/j3-disabled.plist`,
  and adds StandardOut/StandardError logging to `/var/log/j3activation.log`;
  the sparse userdata update replaces
  `/private/var/db/com.apple.xpc.launchd/disabled.plist` with a symlink to
  `/private/etc/j3-disabled.plist` (md0 root is read-only, so HorizonSetup's
  per-boot O_TRUNC write fails harmlessly and launchd sees an empty override).
  Diagnostics keep taskinfo securityd (2 s), taskinfo lockdownd (2 s) and
  `/bin/ps` (1 s), and switch the spindump job back to
  `lockdownd 1 200 -wait -onlyTarget -proc SpringBoard -proc backboardd`
  every 2 s to capture the next UI/lock-screen blocker.  Rootfs backup
  `out/rootfs-j3-run100.hfsx`, diff 80 4 KiB blocks / 23 runs; sparse
  userdata update `var100.img` -> `var101var.img`, 9 blocks / 5 runs; kernel
  unchanged (Run 92 `e6da18843b76e2cc603f129269edda2d273566de0e834313ef90917ff692710e`).

* Run 101 result (var101 + diag101): still Apple logo.  The keychain DB
  remained intact (163,840 B main DB with genp/keys rows, sqlite integrity
  ok, WAL 0 B, shm touched 02:48:32) and securityd PID109 again did its
  one-time keychain queue work then drained (taskinfo rt3 waiting).  However
  `mobileactivationd` never appeared in `j3ps.log` and
  `/var/log/j3activation.log` was never created, so the enabled plist was
  not exercised/started.  Lockdownd PID8 progressed through pair-record
  cleanup, chaperone migration, `__rollme_block_invoke` and CI/USB
  notification, then logged `__check_on_identity_block_invoke: identity
  check` at 02:48:30 — and disappeared immediately, with launchd starting a
  fresh lockdownd PID118 at 02:48:30 (55 startup lines through
  `resetPairingState`/notify_configd before the system stopped at ~02:48:32).
  Unlike Run 100, PID8 never emitted the `MAEGate_GetActivationState:
  function entry` line; the prior completed report `lockdownd_8.22`
  (02:48:27) still showed lockdownd main waiting in Security XPC, SpringBoard
  waiting in FrontBoard/BackBoardServices/BaseBoard mach_msg, and backboardd
  actively rendering the Apple logo in ProgressUI/QuartzCore/CoreGraphics.
  No new CrashReporter files, no diag exception/restart, and no new
  SpringBoard.log lines.  This indicates lockdownd died/respawned at the
  identity-check/activation-state call (or was idle-exited), before the
  enabled mobileactivationd was requested.  Two confounders are removed in
  Run 102: set `RunAtLoad=true` on the stock `com.apple.mobileactivationd`
  plist so launchd must launch it at boot (and its stdout/stderr goes to
  `/var/log/j3activation.log`, directly proving load/disable state), and
  replace the host-created `/private/etc/j3-disabled.plist` with a root:0
  0644 inode (reusing the disabled adid plist inode) in case launchd
  ignores non-root override files.  Diagnostics focus on the identity crash:
  fast lockdownd-only spindump (`lockdownd 1 100 -wait -onlyTarget`, 1 s)
  to catch the exact stack before respawn, taskinfo mobileactivationd every
  2 s, taskinfo lockdownd every 2 s, taskinfo SpringBoard every 2 s
  (re-enabled ReportCrash.Jetsam slot), and `/bin/ps` every 1 s.  Rootfs
  backup `out/rootfs-j3-run101.hfsx`, diff 69 4 KiB blocks / 22 runs; kernel
  and userdata unchanged.

* Run 102 result (var102 + diag102): still Apple logo.  The
  `RunAtLoad=true` mobileactivationd plist did load, but launchd spawned it
  as `xpcproxy com.apple.mobileactivationd` (PID18) and never exec'd the
  target: `j3activation.log` was absent and `taskinfo mobileactivationd`
  produced 0 bytes.  The same was true for the other boot-time Adaptive
  jobs: `xpcproxy com.apple.mobile.installd`, `com.apple.powerd` and
  `com.apple.assertiond` remained xpcproxy placeholders for the entire boot
  (while Interactive/App jobs ran their real binaries).  Lockdownd PID12
  stayed alive and advanced to 02:48:39 (through pair-record cleanup,
  chaperone migration, configd/USB notification), but the 1 s lockdownd-only
  spindump added enough CPU contention to slow startup: `lockdownd_12.43`
  (02:48:37) still shows its main thread blocked in the Security framework
  XPC path, taskinfo at rt70 (~02:48:39) shows all lockdownd threads waiting,
  and securityd PID148 only appeared in the last two ps snapshots before
  the system silenced at ~02:48:40 (keychain `-shm` mtime 02:48:40).
  SpringBoard PID14 taskinfo was waiting throughout; backboardd only logged
  Apple-logo progress; no new SpringBoard.log lines, no crash report, no
  diag exception/restart.  So the identity crash did not recur, but the
  heavy spindump made lockdownd miss the securityd reply window.  Run 103
  drops activation work (mobileactivationd disabled again — user direction:
  activation is not a priority; focus on userspace / Setup screen), cuts
  diagnostic load (spindump back to 1 s/3-process every 10 s; taskinfo
  securityd, lockdownd and SpringBoard every 2 s; `/bin/ps` every 1 s), and
  converts every enabled `POSIXSpawnType=Adaptive` LaunchDaemon plist
  (UIKit.pasteboardd, assertiond, cfprefsd.xpc.daemon, containermanagerd,
  lsd, mobile.installd, mobilegestalt.xpc, powerd, tccd) to `Interactive`
  so launchd launches the real targets directly instead of through the
  xpcproxy trampoline.  Rootfs backup `out/rootfs-j3-run102.hfsx`, diff 147
  4 KiB blocks / 40 runs; kernel and userdata unchanged.

* Run 103 result (var103 + diag103): still Apple logo, but several major
  userspace blockers cleared.  Converting Adaptive→Interactive worked:
  `installd` PID13, `powerd` PID15, `assertiond` PID17,
  `com.apple.MobileInstallationHelperService` PID93, `MobileGestaltHelper`,
  `containermanagerd`, `securityd` and `distnoted` all ran as their real
  binaries (no stuck `xpcproxy` placeholders in the final snapshots).
  Lockdownd PID12 reached `__check_on_identity_block_invoke: identity check`
  at 02:48:37, logged `MAEGate_GetActivationState`, returned
  `no activation state yet` at 02:48:38, then ran the notification worker
  and configd/USB notification through 02:48:38.  SpringBoard PID14 made
  real UI progress: `lockdownd_12.46` at 02:48:30 shows its main thread
  actively in dyld/ITMLKit/libxml2 loading/parsing, and backboardd was in
  QuartzCore/CoreGraphics/CoreBrightness plus BaseBoard/MobileGestalt and
  containermanagerd waits; installd logged `Reboot detected` and
  `checkMountPoint`, and its MobileInstallation helper was running.  The
  system still silenced at ~02:48:38 with keychain `-shm` mtime 02:48:38:
  securityd PID132 had run its keychain queue at 44% CPU (taskinfo rt4) then
  went waiting by rt6, but ps left it in `Us` and taskinfo still showed
  thread 0x1f7 `TH_STATE_UNINTERRUPTIBLE`.  SpringBoard taskinfo at rt68 was
  all waiting; SpringBoard.log gained no new logger lines and backboardd had
  only Apple-logo ProgressUI lines.  lsd never ran and `/var/db/lsd` stayed
  empty.  Run 104 keeps activation disabled, sets `RunAtLoad=true` on lsd
  (now Interactive) so it builds the app-library database early for
  SpringBoard/installd, and retargets diagnostics to capture the 02:48:38
  stop: `spindump securityd 1 500 -wait -onlyTarget -proc lockdownd` every
  1 s (idle until securityd appears), `taskinfo securityd` every 1 s,
  `taskinfo lockdownd`/`SpringBoard` every 2 s, `/bin/ps` every 1 s.
  Rootfs backup `out/rootfs-j3-run103.hfsx`, diff 43 4 KiB blocks / 12 runs;
  kernel and userdata unchanged.

* Run 104 result (var104 + diag104): still Apple logo.  `lsd` now runs
  (PID15) alongside real `installd`, `powerd`, `assertiond`,
  MobileInstallationHelperService, containermanagerd and securityd, but
  `/var/db/lsd` stayed empty and installd logged only `Reboot detected` /
  `checkMountPoint` — no `Fetch installed apps requested by lsd` request yet.
  Lockdownd PID12 completed `identity check`, `MAEGate_GetActivationState`,
  `no activation state yet`, notification worker and configd/USB notify by
  02:48:38 and all its threads were waiting by rt70.  The securityd spindumps
  captured PID140 cleanly: `securityd_140` (02:48:30) shows startup/ASL+notify
  work, and `securityd_140.2` (02:48:36) shows all threads waiting/sleeping —
  it was not stuck or uninterruptible at that point (taskinfo rt17/rt19 also
  all waiting).  SpringBoard PID14 was all waiting by rt70 with no new
  SpringBoard.log logger lines; backboardd was still only ProgressUI/Apple
  logo; keychain `-shm` mtime updated at 02:48:39 and all logs stopped then.
  The last ps snapshot (579) was unusual: diagnostic jobs were appearing as
  `xpcproxy com.apple.ReportCrash.{StackShot,Jetsam,SafetyNet}` placeholders
  and securityd PID140 had just disappeared, consistent with launchd
  stopping/blocking as it tried to spawn the next diagnostic cycle.  Run 105
  targets that exact point: `spindump launchd 1 1000 -wait -onlyTarget -proc
  SpringBoard -proc lsd` every 2 s, `taskinfo lsd` every 2 s (log
  `/var/log/j3task_lsd.log`), `taskinfo lockdownd`/`SpringBoard` every 2 s,
  `/bin/ps` every 1 s, and adds `/var/mobile/Library/Logs/j3lsd.log` as
  lsd's StandardOut/ErrorPath.  Rootfs backup `out/rootfs-j3-run104.hfsx`,
  diff 71 4 KiB blocks / 9 runs; kernel and userdata unchanged.

* Run 105 result (var105 + diag105): still Apple logo.  All userspace
  processes remained alive (`installd`, `lsd`, `powerd`, `assertiond`,
  `backboardd`, `SpringBoard`, `securityd`, `lockdownd`, etc.); lsd stdout
  log stayed empty but taskinfo showed all lsd threads waiting (not busy).
  The new launchd spindumps (`launchd_1`..`launchd_1.8`) captured the
  pre-stop state.  `launchd_1.8` at 02:48:37 shows SpringBoard main thread
  blocked in `FrontBoard + 129435 -> BackBoardServices (BKSSystemApplication/
  client) -> BaseBoard -> mach_msg`, i.e., waiting synchronously for
  backboardd's system-application reply (`checkIn`/`shouldWaitForDataMigration`
  path), not for lockdownd/lsd directly.  lsd main was in MobileCoreServices/
  CoreFoundation waiting on XPC; all lsd threads waiting.  Launchd itself
  was healthy at 02:48:37 except a DispatchQueue 18 worker inside
  `posix_spawnp` in the kernel (spawning the next job); logs stopped at
  ~02:48:39, right after launchd's spawn activity.  Backboardd log still
  ended at ProgressUI Apple-logo lines; SpringBoard.log gained no new lines.
  Suspicion: high-rate diagnostic spawning/I/O (ps 1 s + three taskinfo 2 s +
  spindump 2 s) may be starving backboardd or triggering the launchd
  posix_spawn stop on the single CPU.  Run 106 cuts diagnostics ~4x and
  focuses them on the actual wait chain: `spindump SpringBoard 1 1000
  -wait -onlyTarget -proc backboardd -proc launchd` every 5 s, `taskinfo
  backboardd` every 5 s (`/var/log/j3task_bb.log`), `taskinfo SpringBoard`
  every 5 s, `/bin/ps` every 3 s, and disables the fifth
  (`com.apple.ReportCrash.Jetsam`) diagnostic job.  Rootfs backup
  `out/rootfs-j3-run105.hfsx`, diff 75 4 KiB blocks / 9 runs; kernel and
  userdata unchanged.

* Run 106 result (var106 + diag106): reducing diagnostics ~4x did not stop
  the silence, which occurred mid-activity around 02:48:36 (diag timer
  115.3 s, keychain `-shm` mtime 02:48:36).  All daemons remained running;
  `SpringBoard_14.12` (02:48:24) and `SpringBoard_14.13` (02:48:31) show
  SpringBoard's main thread actively loading MediaLibraryCore, while
  backboardd's main thread was actively decoding
  `ProgressUI.framework/apple-logo@2x~iphone.png` through ImageIO/AppleJPEG/
  libz at 02:48:31.  taskinfo at rt66 showed backboardd still active (thread
  0x1b1 had 82% CPU over the last tick) and SpringBoard waiting, and
  launchd_1.8 was idle.  No single stable userland wait was blocking — the
  whole system stopped while SpringBoard/backboardd were mid-startup.
  Across Runs 103-106 the last console ring lines before the stop are always
  a late `watch armed` pair, i.e., a large md1 read re-arming the shim's
  debug SYSCNT FIQ status poll (`exy_dbg_watch=1` -> `exy_debug_poll` every
  250 ms).  Since that debug poll is leftover instrumentation (and can be
  re-armed even after the first display swap cleared it), Run 107 disables
  runtime FIQ debug-watch arming in `tools/xnushim_j3/emmc.c`
  (`is_scan_read = 0`) and rebuilds the kernel (sha256
  `de1dea4d2a206d21b59d90715b47ee69768aef3a534f84fe85c4d11a5cb6993d`;
  previous Run 92-106 kernel backed up as `out/xnu-boot-run106.img`).
  Rootfs (Run 106 light diagnostics) and userdata are unchanged.  This tests
  whether the debug FIQ status poll is what freezes userland mid-progress.

* Run 107 result (var107 + diag107): regression — the device stayed on the
  kernel framebuffer console before backboardd took over the Apple-logo
  display.  Console showed launchd boot messages up to 02:48:16 (notifyd
  PID19 activated much later than normal, then launchd +85529 0x3), diag
  timer only 97.6 s, and var107 was unchanged from var106 except a single
  0-byte `/tmp/SpringBoard_14.14.spindump.txt`; no diagnostic logs were
  flushed, consistent with the system stalling/slowing before normal userspace
  mounts/logging.  The Run 107 patch set `is_scan_read = 0`, which removed not
  only the debug FIQ status poll but also the GIC/SYSCNT reconfiguration block
  (GICC_PMR/CTLR, ID63 group/enable, SYSCNT alarm) that proved to be needed
  for normal interrupt/timing behavior.  Run 108 restores the full
  `is_scan_read` block and keeps only `exy_dbg_watch = 0` (so the GIC/SYSCNT
  reconfiguration still runs, but the periodic debug status poll is not
  enabled).  Kernel rebuilt: sha256
  `e2300f11d27d9b0b425f4c54b1a39f2292c4bc60d22e5704a7efc766a3cbe1cd`
  (Run 107 image backed up as `out/xnu-boot-run107.img`; Run 106 working
  kernel remains `out/xnu-boot-run106.img`).  Rootfs and userdata unchanged
  from Run 106.

* Run 108 result: user reported the same pre-Apple-logo console hang as Run
  107, so the kernel-side FIQ-watch experiment was reverted.  Restored
  `tools/xnushim_j3/emmc.c` to the Run 106/commit 6a3ba18 state, rebuilt the
  kernel, and verified it reproduces the exact Run 92–106 image hash
  `e6da18843b76e2cc603f129269edda2d273566de0e834313ef90917ff692710e`
  (Run 106 backup `out/xnu-boot-run106.img` unchanged).  Run 109 is rebased
  on the working Run 106 kernel + rootfs (`out/rootfs-j3-run106.hfsx`).
  The one functional change from Run 106 is diagnostic-side: disable the
  CPU-heavy `com.apple.ReportCrash.StackShot` spindump job entirely (on the
  single CPU spindump was running most of the time and may be distorting the
  backboardd/SpringBoard startup), keeping only lightweight `/bin/ps` every
  5 s and `taskinfo` for SpringBoard/backboardd every 10 s.  Rootfs diff vs
  Run 106: 73 4 KiB blocks / 10 runs; var unchanged; kernel back to exact
  Run 106 `e6da1884...`.

* Run 109 result (var109 + diag109): with the exact Run 106 kernel
  (`e6da1884...`) and Run 106 rootfs minus the heavy spindump job, the
  device again reached the Apple-logo display (`FDISP swap=1/2 rows=1280`)
  and userspace ran normally until ~02:48:32 (diag timer 112.3 s).  All
  real daemons were present; lockdownd PID12 completed `identity check`,
  `MAEGate_GetActivationState`, `no activation state yet`, notification
  worker and configd/USB notify by 02:48:29 and was idle.  At the final ps
  snapshot securityd PID39, MobileGestaltHelper PID41 and distnoted PID40
  had just appeared; keychain `-shm` mtime is 02:48:32.  taskinfo at rt59
  showed SpringBoard main-thread and backboardd main-thread both RUNNING
  (45%/51% CPU over the last tick), then no further snapshots were written;
  SpringBoard.log gained no new lines.  Disabling spindump alone did not
  prevent the mid-activity stop, so Run 110 reduces diagnostics to a single
  ultra-light `/bin/ps` every 10 s (disables taskinfo SpringBoard/backboardd
  jobs) to test whether taskinfo/process-sampling load or spawn frequency is
  disturbing startup, while keeping a minimal process log.  Rootfs backup
  `out/rootfs-j3-run109.hfsx`, diff 73 4 KiB blocks / 9 runs; kernel exact
  Run 106 `e6da1884...`; userdata unchanged.

* Run 110 result (var110 + diag110): with diagnostics cut to a single
  `/bin/ps` every 10 s (no spindump/taskinfo), the system still stopped at
  ~02:48:31 (diag timer 111.7 s), essentially identical to Run 109
  (~02:48:32).  `FDISP swap=1/2` occurred and SpringBoard/backboardd were
  still `Rs` at the last snapshot; lockdownd finished `identity check`,
  activation-state fallback, notifications and configd/USB handling at
  02:48:30; securityd PID27, MobileGestaltHelper PID28 and distnoted PID29
  appeared in the final snapshot; keychain `-shm` mtime 02:48:31;
  SpringBoard.log stayed unchanged.  Therefore diagnostic load is not the
  cause: this is a wider kernel/system-level stop while SpringBoard/
  backboardd are still progressing.  The strongest repeating correlate is
  securityd/keychain activity (`keychain-2.db-shm` mtime matches the stop
  second in Runs 100-110).  Run 111 keeps the exact Run 106 kernel/rootfs
  baseline but disables `com.apple.securityd` to test whether removing the
  keychain/SHM writer prevents the global stop; if lockdownd then fails or
  crashes, that itself will be visible and tell us whether securityd is the
  trigger.  Rootfs backup `out/rootfs-j3-run110.hfsx`, diff 5 blocks / 2
  runs; kernel and userdata unchanged.

* Run 111 result (var111 + diag111): disabling `com.apple.securityd` worked
  (securityd is absent from all Run 111 ps snapshots) and
  `keychain-2.db-shm` was not modified, yet the system still stopped at
  ~02:48:32 (diag timer 111.2 s; lockdownd last log 02:48:28; SpringBoard/
  backboardd still active; `FDISP swap=1/2`; MobileGestaltHelper appeared in
  the final snapshot).  This eliminates securityd/keychain as the cause.
  Across Runs 100, 103-106, 109-111 (and the earlier keypair-store runs
  90/91/97), the stop consistently follows **lockdownd finishing its startup
  sequence** within 0-4 s, regardless of diagnostics, keychain or securityd.
  The remaining fork is whether the trigger is lockdownd's completion/ready
  handoff (or SpringBoard's reaction to it) or an independent system-wide
  issue.  Run 112 resets to the Run 110 rootfs (Run 106 kernel + minimal ps
  every 10 s) and disables `com.apple.mobile.lockdown` to test if the stop
  disappears when lockdownd never completes/SpringBoard stays blocked on it.
  Rootfs backup `out/rootfs-j3-run110.hfsx` (also saved Run 111 as
  `out/rootfs-j3-run111.hfsx`), diff 64 4 KiB blocks / 6 runs; kernel exact
  Run 106 `e6da1884...`; userdata unchanged.

* Run 112 prep: combines the user-requested lockdownd A/B test with kernel
  FIQ/timer hang diagnostics.  Rootfs = Run 110 baseline (securityd and
  minimal 10 s ps enabled) with `com.apple.mobile.lockdown` disabled
  (backup `out/rootfs-j3-run112.hfsx`; diff vs Run 111 = 33 4 KiB blocks / 12 runs).  Kernel
  changes (new `out/xnu-boot.img` sha256
  `1380c20f59e14e8ab7650c8e43fd40f4e670b865a4311707dd0ab4add895ad99`)
  keep the exact Run 106 layout (top 0x81278000, rootdisk 0x81275000) and
  all critical `is_scan_read`/GIC/SYSCNT code untouched, and add:
  - `emmc.c` debug FIQ (ID63, 250 ms) records a 16-word sample (GPTIMER1
    ticks, exact interrupted PC from LR/SPSR T bit, interrupted CPSR/SPSR,
    current thread from TPIDRPRW, cpu_data, IRQ id, FIQ counters,
    GICC_HPPIR, GICD_ISENABLER1/ISPENDR1, GPTIMER0 CTL/INT, SYSCNT count,
    handler CPSR) into a 64-entry recent ring (16 s) and into a 160-slot
    fixed window covering 85..125 s (40 s at 250 ms).
  - The same debug FIQ persists from IRQ-disabled FIQ context to raw
    userdata at +1 GiB+1 MiB: [0..4K] extended 512-byte header + console
    ring, [4K..8K] recent ring, [8K..18K] 85..125 s window.  Header/latest
    ring are written every 1 s, window every 5 s and once after 125 s, so
    post-stall timer/FIQ/watchdog activity is recorded even if XNU and all
    userspace threads stop.  SDHOST registers are accessed through a
    TTBR1 high mapping (ml_io_map of 0x20600000) to stay safe during
    user-protected copyin; writes are skipped whenever HFS/eMMC strategy
    I/O is active.  `exy_debug_poll` also counts XNU timer0 FIQ (ID60).
  - `disp.c` no longer clears `exy_dbg_watch` on the first UI swap; the
    debug FIQ stays alive after the Apple logo while the status strip is
    suppressed by `exy_display_active` so the UI is not overdrawn.
  - Extended diagnostic fill moved from core shim_hw.c to `.drv` `diag.c`
    to keep core shim within its padding budget; header words 64..117
    expose the new state (magic J3D2), and strategy snapshots now copy the
    full 512-byte header.  TWRP diag pull must read 5 blocks (20 KiB)
    instead of 1 to include the rings.

* Run 112 result (var112 + diag112 20 KiB): the extended kernel FIQ/timer
  diagnostics worked and persisted 16 FIQ raw-eMMC checkpoints (err=0, four
  85-125 s window writes err=0, SDHOST high VA `sh_base=0xc37ad000`).
  The minimal 10 s ps log appended one new boot with lockdownd absent
  (PIDs shifted: 12=installd, 13=SpringBoard, 16=backboardd; no
  lockdownd/securityd in the final snapshot, MobileGestaltHelper PID26 and
  distnoted PID27 just appeared), lockdownd.log unchanged, SpringBoard.log
  gained no lines, and backboardd only reached the apple-logo image load at
  02:48:28 before stopping.  So disabling lockdownd does not prevent the
  stop (last timer 108.755 s vs 111.2-112.3 s in Runs 109-111).
  The FIQ window (85..108.6 s, 92 nonzero samples at 250 ms) shows the CPU
  was actively running in both userspace and kernel right up to the end:
  59 SVC / 32 USR-mode samples; in the window every SPSR except one brief
  kernel entry at t=86.522 had I=0 and F=0 (only 68 of 13117 total FIQs
  ever saw IRQ masked), so there was no idle/halt or IRQ/FIQ-masked spin
  before the stop.  Dominant sample PCs were our eMMC path in `.drv`
  (`ticks_now` 0x81100a6c, `sdhost_xfer` 0x81100e70, `copy_in`
  0x81100c2a; 58/92 window samples) and userland libsystem_pthread
  (0x24b2xxxx) / QuartzCore (0x274fc1fc, 0x27545488), with threads
  c06b32e0 (46) and c06172e0 (40).  Last ID63 sample was t=108.082
  (PC=0x8004f3f4, SPSR=a0001833, thread c0790170), then a 108.582 sample
  PC=0x81100c2a SVC I=F=0; at the final strategy snapshot t=108.755 the
  latest raw FIQ (ID60) was PC=0x81100a6e (`ticks_now`), SPSR=0x80000033,
  total FIQ count 13117 (10143 ID60 since watch armed, 239 ID63 samples),
  wdt_feeds=150.  GIC/timer state was normal at that point (HPPIR=0x3ff,
  ISENABLER1=0x90000000 for ID60+ID63, ISPENDR1=0, GPTIMER0 ctl=0x80,
  SYSCNT running).  No panic/restart/exception (`restarts=0,last_exc=0`).
  Thus there is no evidence of CPU halt/idle or interrupt masking before
  the final 250 ms; the stop is abrupt between t=108.755 and the next
  250 ms ID63 tick (or the next 1 s FIQ persist); no post-stop samples
  reached eMMC, meaning timer/FIQ activity did not continue after the
  stop.  Caveat: FIQ persistence is intentionally skipped while
  `emmc_in_strategy`/`emmc_io_busy` is set, and the final header was a
  strategy snapshot (t=108.755) while CPU samples were in the eMMC path;
  a stop inside eMMC strategy/snapshot with eMMC busy would also block
  FIQ persistence.  Next diagnostic should record/force a post-stall
  checkpoint when eMMC busy is stuck >2-3 s (or record the busy-stuck
  state in a persistable path), and hook `_panic`/other halt paths, to
  distinguish an interrupt-masked kernel hang/panic from a stuck eMMC
  strategy path.

* Run 113 prep: closes the two Run 112 ambiguities and returns to the
  normal minimal rootfs.  Rootfs is the Run 110 baseline restored
  (lockdownd + securityd enabled, only the 10 s `/bin/ps` diagnostic;
  backup `out/rootfs-j3-run113.hfsx`, diff vs Run 112 = 64 4 KiB blocks /
  6 runs; kernel unchanged).  Kernel (`out/xnu-boot.img` sha256
  `eb69f81f446350d32cfa0e643936f7b0e5b39d17cf072c6696913ea322bf3998`,
  exact Run106 layout top=0x81278000/rootdisk=0x81275000) adds:
  - direct entry hooks on both panic handlers: `_panic` at 0x80020ec0 and
    the unnamed panic variant at 0x80020f6c (Thumb B.W to core stubs
    `exy_panic_entry_a/b`, which preserve/replay the displaced prologue
    instructions).  The old single call-site hook at 0x800cca2c is removed
    so all callers pass through the entry hooks.  The handlers record
    panic count/arg0/caller-LR/kind in persistent metadata words 16..19
    and take the raw-eMMC snapshot before panic output.
  - eMMC busy-stuck detection in the 250 ms FIQ: tracks SYSCNT-based busy
    duration for `emmc_in_strategy`/`emmc_io_busy` (max duration in
    header word125); if busy persists >5 s, the FIQ resets the stuck
    SDHOST transfer if needed and forces a persist (count/kind in words
    123/124).  This distinguishes a CPU/FIQ halt or masked interrupt hang
    from a stop inside eMMC strategy where the old busy guard silently
    skipped persistence.
  - diag header words 118..125 now expose panic and busy-stuck state;
    `cpu_data` sampling range fixed to accept XNU 0xc0xxxxxx thread/cpu_data
    addresses.  TWRP diag pull remains 5 blocks (20 KiB).

* Run 113 result (var113 + diag113): regression diagnosed.  The device
  stopped much earlier than Run 112: diag113 last snapshot timer 55.36 s
  (only ~3 s after launchd start), console reached HorizonSetup done and
  launchd service warnings, then no Apple logo; var113 had no new files
  (stop before ps/file writes).  The FIQ window showed 28 ID63 samples
  from ~48.6 s, active CPU with interrupts enabled and no panic
  (`panic_count=0`), busy_since_idle=54916 ms, max_busy_ms=4500, forced=0.
  The new Run 113 busy detector was flawed: it sampled `emmc_in_strategy`
  every 250 ms and accumulated across separate HFS I/O operations whenever
  the gaps were shorter than the sample interval.  It reached 4.5 s at the
  last snapshot and would exceed the 5 s threshold shortly after, forcing
  an SDHOST reset/raw write during an active HFS eMMC transfer — matching
  the on-screen `eMMC read fail` and immediate pre-Apple-logo stop.  Run
  114 keeps the panic entry hooks and FIQ diagnostics but replaces the
  sampled busy timer with exact per-strategy/per-transfer start timestamps
  recorded in `emmc.c` (`emmc_strategy_since_ms`, `emmc_io_since_ms`,
  SYSCNT 1 kHz) and raises the stuck threshold to 10 s, only resetting
  SDHOST when a single `emmc_io_busy` transfer itself has been active for
  >10 s.  Rootfs unchanged from Run 113 (Run 110 baseline); kernel only.
  New `out/xnu-boot.img` sha256
  `97e38c10f5de164c7a756837eeae7adc137389ef18defe3accded325a88f829c`
  (layout unchanged top=0x81278000/rootdisk=0x81275000).

* Run 114 result (var114 + diag114): the Run 113 eMMC regression is gone
  and the normal baseline behavior is restored.  The system reached
  launchd, lockdownd completed `identity check` / `MAEGate_GetActivationState`
  / `no activation state yet` at 02:48:30, ps appended 5 snapshots with
  final PIDs including lockdownd 12, SpringBoard 14, lsd 15, backboardd 17,
  securityd 27, MobileGestaltHelper 28 and distnoted 29; backboardd reached
  the apple-logo image load at 02:48:30; SpringBoard.log gained no lines;
  Keychains/-shm changed and `/run/lockdown.sock` was created.  The corrected
  eMMC busy tracker reports `max_busy_ms=49`, `busy_ms=0`,
  `forced_count=0`, so there was no eMMC busy/stuck transfer and no forced
  reset or read failure.  No panic entry fired (`panic_count=0`), no
  exception/restart (`restarts=0,last_exc=0`).  The FIQ still stopped
  abruptly at the same stage: last ID63 sample t=112.808 s
  (PC=0x2499250a in libdispatch, USR Thumb, SPSR=0x20000030, thread
  c070b8b0), followed by a successful FIQ persist at t=112.815 s (header
  reason=1, err=0); no ID63 sample at the next 250 ms tick (113.058 s) or
  later.  Window 85..112.8 s had 110 samples, 33 user / 76 SVC / 1 IRQ,
  all with I/F enabled except the IRQ-mode entry (I=1,F=0); CPU was active
  in libsystem_pthread (thread c0703170, 46 samples) and the eMMC path
  (thread c0702ba0, 45 samples); GIC/timer state at the last persist was
  normal (HPPIR=0x3ff at sample, ISENABLER1=0x90000000, GPTIMER0/SYSCNT
  running).  Thus the global stop is reproducible at ~108-113 s despite
  rule-outs of diagnostics, securityd, lockdownd, eMMC busy/forced reset,
  panic entry paths, and interrupts-enabled blocking; CPU/FIQ/timer do not
  continue after the stop.  Remaining possibilities are an interrupt-masked
  kernel spin/deadlock or exception/halt path not reaching either hooked
  panic entry, or a hardware/CPU state stop; next diagnostics should
  capture the post-stop state through an independent path (e.g. a periodic
  non-maskable/WDT-like reset with pre-reset RAM marker, or hooks on kernel
  fatal/abort/spin paths) rather than more userspace toggles.

* Run 115 prep: high-resolution capture of the final ~250 ms before the
  stop.  Rootfs unchanged from Run 114 (only KERNEL flash needed).  Kernel
  (`out/xnu-boot.img` sha256
  `8c1e1e0a50a43d6253ff2a96903797607902f25af62f8e50fd18ff517078a205`)
  keeps Run 114's corrected per-transfer busy tracker and panic entry hooks,
  and adds:
  - In the 100..122 s window the SYSCNT ID63 debug FIQ runs every **10 ms**
    instead of 250 ms (outside the window still 250 ms), so the 64-entry
    sample ring covers 0.64 s at 100 Hz around the stop.
  - During the same window the FIQ persists the header sector every ~50 ms
    (latest sample <=50 ms old) and the recent-ring block every ~250 ms;
    outside the window the normal 1 s persistence remains.  New header
    words 126/127 expose last high-rate header SYSCNT ms and fast-header
    write count; max_busy_ms/forced counters remain active.
  - `exy_halt_restart` now invokes the panic snapshot hook before its
    watchdog-feeding loop, covering terminal halt paths that bypass the two
    panic entry hooks.  Exact Run106 layout preserved
    (top=0x81278000, rootdisk=0x81275000; core 3692 < 3824).

* Run 115 result (var115 + diag115): the 100 Hz FIQ window worked and
  narrowed the stop to <50 ms.  157 high-rate header writes succeeded
  (last_high_sc=114912, last header/sample timer 110.846 s, err=0);
  max_busy_ms=48, forced=0, panic_count=0, no eMMC errors.  The last
  persisted sample at t=110.846 s was SVC ARM with I/F enabled
  (SPSR=0x20000013), PC=0x8050b720 in `com.apple.kpi.bsd`, thread
  c06d4000, cpu_data=0x803ff000; live GIC/timer registers normal
  (HPPIR=0x3ff, ISENABLER1=0x90000000, SYSCNT alarm 10 ms ahead), and the
  10 ms SYSCNT alarm due ~110.856-110.896 s never produced another
  persisted sample.  The persisted high-rate ring (110.326..110.716 s at
  10 ms) shows continuous kernel/user activity across many threads with
  interrupts enabled; last ring sample at 110.716 was thread c06ed450 in
  AppleEffaceableNANDNOR (`0x80f1729a`).  var115 reached the same stage
  (lockdownd identity check/no activation state 02:48:30, ps 5 snapshots,
  backboardd apple-logo load, SpringBoard.log unchanged).  Importantly,
  auditing the FIQ path found a concrete latent bug: while Run 68 moved
  GICD/GICC/GPTIMER0 to TTBR1 high VAs, the debug FIQ still accessed
  SYSCNT at low identity VA `0x40230000` in `fiq.S` (ID63 ack) and in
  `exy_debug_poll`/`fiq_record_sample`/`fiq_maybe_persist`/`exy_diag_fill_drv`.
  During `__ARM_USER_PROTECT__` copyin TTBR0 switches to the user page
  table, so a debug FIQ in that window can take a data abort in FIQ mode
  and freeze without reaching the panic/halt hooks or producing another
  FIQ — matching the abrupt, panic-free, <50 ms stop.  Run 116 maps
  SYSCNT with `ml_io_map(SYSCNT_PA, 0x1000)` in `exy_remap_periph` into a
  new global `syscnt` high VA and updates `fiq.S`, `emmc.c` and `diag.c`
  to use only that VA on the FIQ path.  Rootfs unchanged; kernel-only
  flash.  New `out/xnu-boot.img` sha256
  `d7d33fbd63f4154a93a2bcb3e1286d6f40b5de72eeeb2b8265ebdd0ed84b6ef8`
  (core 3728 < 3824, layout unchanged top=0x81278000/rootdisk=0x81275000).

* Run 116 result (var116 + diag116): mapping SYSCNT to a TTBR1 high VA
  removed the latent low-VA FIQ hazard but did **not** stop the global
  freeze.  The system again reached the same stage (lockdownd identity
  check / no activation state at 02:48:32, ps 5 snapshots ending with
  securityd PID28/MobileGestaltHelper PID27, backboardd apple-logo load,
  SpringBoard.log unchanged) and stopped at t=113.006 s (<50 ms after the
  last persisted high-rate header; next high-rate header was due ~113.056 s).
  High-rate counters: high_hdr_count=165, attempts=21, err=0, max_busy_ms=49,
  forced=0, panic_count=0, restarts=0, last_exc=0; no eMMC errors.  The
  last persisted sample (t=113.006 s) was SVC ARM with I/F enabled
  (SPSR=0x20000013), PC=0x8050bb04, thread c0910740, cpu_data=0x803ff000;
  PC 0x8050bb04 and Run 115's 0x8050b720 are both inside the same SHA-256
  transform in `com.apple.kpi.bsd` (NEON/ARM code; SHA256 K0 constant at
  ���8050c4f0).  The persisted 10 ms ring (112.146..112.776 s) shows the
  CPU running our eMMC path (thread c090f5d0, c0771ba0, c07738b0) and
  userland (c090f5d0 at 0x24b235fc) with interrupts enabled; no idle/masked
  state.  Thus the next issue is still the same abrupt platform stop, not
  a new userspace failure; remaining candidates are a fatal exception/halt
  path not reaching the hooked panic/halt_restart entries, an interrupt-
  masked spin, or a CPU/hardware state stop.  The repeated final samples in
  kpi.bsd SHA-256 (both Runs 115/116) and the lack of post-stop activity
  suggest next testing either exception-vector/fatal-path capture (data/
  prefetch abort, undefined, Debugger) or a controlled run with kernel
  raw-eMMC/FIQ persistence writes suppressed while keeping ps/console to
  rule out the diagnostic path itself.

* Run 117 prep: characterise the SHA-256 / code-signing path at freeze and
  raise sampling resolution.  Rootfs unchanged (kernel-only flash).  Kernel
  (`out/xnu-boot.img` sha256
  `fc24fbc7cc2514fb495d7b9d4870de9902fd45bba5372374ebe68e611cbd49ec`)
  keeps Run 116's SYSCNT high-VA fix and adds:
  - ID63 FIQ sampling at **1 ms** in the 108..121 s window (extended
    slightly around the requested 110..120 s to cover all observed stop
    times), 250 ms elsewhere; SYSCNT alarm is re-armed after persistence
    work to avoid backlog from slow eMMC writes.
  - Recent ring remains 64 entries (now ~64 ms at 1 ms sampling); high-rate
    ring persistence every ~100 ms and header persistence every ~50 ms.
    Header word117 now reports maximum FIQ sample overshoot (ms beyond the
    requested interval), and word112 packs counts of overshoots >5 ms
    (bits0..9), >50 ms (bits10..19) and >250 ms (bits20..29), directly
    testing the long IRQs-off critical-section hypothesis.
  - `fiq.S` saves the interrupted r0-r7 for `exy_debug_poll`; when the
    sampled PC is inside the SHA-256 transform range 0x8050b19c..0x8050c104,
    a dedicated 512-byte record is captured at 0x9ff60000 and persisted to
    raw userdata sector `diag_base+36` (byte offset 18432 from diag base,
    included in the existing 20 KiB/5-block pull).  It records timer, PC,
    LR, SPSR, thread, cpu_data, interrupted SP (via a temporary mode switch
    to read the interrupted bank, using SYS for USR), r0-r7 (r2 = remaining
    blocks, r4 = SHA state pointer, r5 = data-block pointer, LR = return),
    up to 8 stack return-address candidates (offset+value), a 32-word stack
    window at SP+240..SP+364 (which contains the saved caller LR and
    arguments), 64 bytes at r5-64 (current SHA data block when kernel VA),
    and 8 words of SHA state at r4.  The SHA record is persisted whenever
    dirty on the next header persist.
  - `sh_base` is no longer exposed in word117 (already verified constant
    high mapping in Runs 112-116); that word is now max overshoot.  SHA
    metadata lives in meta[28..31] (dirty/capture/persist/error), gap stats
    in meta[32..37], and meta zeroing expanded to 40 words.

* Run 117 result (var117 + diag117): 1 ms sampling and SHA capture worked,
  and moved the final path out of SHA-256.  Stop at t=112.741 s (last
  persisted ring sample t=112.7394 s, header write 112.741 s); no panic
  (`panic_count=0`), no forced reset (`busy_ms=0`, `max_busy_ms=50`,
  `forced=0`), err=0, same userspace stage (lockdownd identity/no
  activation state 02:48:32, ps 5 snapshots, backboardd apple-logo load,
  SpringBoard.log unchanged).
  The dedicated SHA record captured 45 entries; latest at t=112.586 s
  (155 ms before stop): PC=0x8050b520 inside the kpi.bsd SHA-256
  transform, SPSR=0x20000013 (SVC ARM, I/F enabled), thread c06a5a20,
  SP=0xc984b9a0, r2=5 blocks remaining (~320 bytes), r4=0xc984baf0
  (state/stack), r5=0x82be9f00 (data pointer), saved caller LR=0x804fb6a1
  inside the hash-update routine at 0x804fb65c (kpi.bsd), with stack
  candidates 0x804fb65d, 0x805278f4, 0x80326bab, 0x8002d5af, 0x80026ebf,
  0x800c2803; 64 bytes at r5-64 and state words were captured.  SHA
  activity ended by ~112.6 s; the last 64 ms ring (1 ms samples,
  112.676..112.7394 s) is almost entirely thread c05fe2e0 in our eMMC path
  (`ticks_now`/`sdhost_xfer`/`copy_in`, plus brief IRQ-masked I=1,F=0
  samples at112.733-112.735) and ends at PC=0x800dc35a inside
  `_buf_flushdirtyblks` (HFS dirty-buffer flush) with SPSR=0x60000033
  (SVC Thumb, I/F enabled).  So the freeze is not inside SHA-256; it occurs
  shortly after 112.739 s during HFS buffer flush / eMMC I/O.
  Gap stats: max reported overshoot 166 ms, gaps>5 ms=6, >50 ms=2,
  >250 ms=0; however the current metric measures entry-to-entry and
  therefore includes time spent inside our own FIQ eMMC persistence writes,
  so a 166 ms FIQ handler cannot yet be distinguished from an external
  IRQs-off section.  Next run should store FIQ exit SC time and maximum
  handler duration separately (external gap = next entry - last exit), and
  reduce/test the high-rate ring-block writes that are adding heavy FIQ
  eMMC load near the stop.

* Run 118 prep: separate FIQ handler latency from external interrupt-off
  gaps and reduce high-rate FIQ eMMC write load.  Rootfs unchanged
  (kernel-only flash).  Kernel (`out/xnu-boot.img` sha256
  `965110416eb81f44a4afccc1767d7b7ff1d954872d9aae3b57d67f2c1fbff493`)
  keeps Run 117's 1 ms sampling (108..121 s) and SHA record, and changes:
  - meta[38]/meta[37] now store last FIQ handler exit SYSCNT and expected
    next interval; external gap overshoot is computed from exit-to-next
    entry, excluding handler duration.  Handler duration is tracked
    separately in meta[39]/[44]/[45] (max ms, >5 ms count, >50 ms count).
  - Header word70 = max FIQ handler duration ms; word71 packs handler
    >5 ms (low16) / >50 ms (high16) counts; word112 packs external gaps
    >5 ms / >50 ms / >250 ms counts (10 bits each); word117 = max external
    gap overshoot ms.  (Ring head/valid are no longer in header words
    70/71; they are derivable from ring_total.)
  - High-rate persistence relaxed from header 50 ms/ring 100 ms to
    header 100 ms/ring 250 ms during the 1 ms window, reducing FIQ raw
    eMMC writes ~60% while keeping final-sample header and SHA capture
    within 100 ms and window persistence unchanged.  Exact Run106 layout
    preserved (top=0x81278000, rootdisk=0x81275000; core 3764 < 3824).

* Run 118 result (diag118; var118 pull failed with gzip error 28/no space on
  /cache, file truncated at 4,124,672 bytes, so userspace logs are
  unavailable for this run): separated timing metrics show the Run 117
  large overshoot was NOT our FIQ handler.  Max FIQ handler duration was
  only 7 ms (handler >5 ms =3, >50 ms=0), while max **external** gap
  overshoot was **195 ms** (external gaps >5 ms=2, >50 ms=1, >250 ms=0),
  i.e. there was a real ~196 ms window with ID63 FIQ not running while the
  alarm was 1 ms.  Stop at t=112.539 s; last persisted sample at
  t=112.5364 s was again inside the kpi.bsd SHA-256 transform
  (PC=0x8050bdc4, SPSR=0x20000013 SVC ARM I/F enabled, thread c06fdd10,
  SP=0xc98db9a0), with SHA record count47 at same t, r2=0x3c (60 blocks
  remaining ≈3840 bytes), r4=0xc98dbaf0 state, r5=0x81a29140 data; the
  64-byte block at r5-64 is executable Thumb code, confirming code-signing
  page hashing; saved caller LR=0x804fb6a1 in the same hash-update routine
  (extra candidates 0x8024ec25, 0x80404818, 0x802d0ad7).  No panic,
  no forced reset (`max_busy_ms=50`, `forced=0`), err=0.  Thus the stop
  still happens during active code-signing/SHA or HFS/eMMC work, but the
  new hard clue is the ~195 ms external FIQ-off gap; a long FIQ-masked
  kernel critical section is real and may be the same mechanism that never
  re-enables at the final stop.
* Run 119 prep: record the context of long external FIQ gaps.  Rootfs
  unchanged; kernel only (`out/xnu-boot.img` sha256
  `f4a9d0e0efe65915193524cbdeb86eb27f4f35080ffa9d62b342f0ee79af37d6`,
  core 3796 < 3824, layout unchanged).  On every external gap overshoot
  >5 ms, a ring of up to 8 events is stored at 0x9ff61000 and persisted
  to sector `diag_base+37` (byte offset 18944, included in the 5-block
  pull).  Sector layout: word0 magic GAP1, 1 total count, 2 max overshoot,
  3 head, 4 persist attempts, 5 last write error, 6 max gap ms; events
  start word8, 13 words each: prev_timer, exit_sc, entry_sc, gap_ms,
  over_ms, prev_pc, prev_lr, prev_spsr, prev_thread, cur_pc, cur_lr,
  cur_spsr, cur_thread.  This will show what the CPU was doing immediately
  before and after the ~195 ms FIQ-off window (e.g., a specific HFS/eMMC
  or code-signing critical section), distinguishing it from a hardware
  delivery stall.

* Run 118 var re-pull (streamed via `adb exec-out ... | gzip -c` to host):
  `var118.img.gz` is now valid (6,549,182 bytes, gzip test OK).  It
  confirms the same userspace stage as Runs 114-117: `ps` appended 5
  snapshots, final snapshot has lockdownd 12, SpringBoard 14, lsd 15,
  backboardd 17, containermanagerd 22, MobileInstallationHelper 25,
  securityd 27, MobileGestaltHelper 28, distnoted 29; lockdownd completed
  identity check / no activation state at 02:48:31-32 and configd/USB
  notify at 02:48:32 (matching diag118 stop t=112.539 s); backboardd reached
  apple-logo image load at 02:48:30; SpringBoard.log unchanged; no new
  files or crash logs in var118.  So userspace is still healthily reaching
  the same startup stage before the kernel-side abrupt stop; the 195 ms
  external FIQ-off gap in diag118 remains the key lead and Run 119 is ready
  to record its previous/next context.

* Run 119 result (var119 + diag119): the two "long external FIQ gaps" are
  explained as artifacts of our own watch-arm code resetting the SYSCNT
  alarm, not IRQ/FIQ-off critical sections.  GAP record ev0: exit_sc
  90460 -> entry_sc 90888 (gap428 ms, over178) at timer86.394 s, exactly
  around the `watch armed` console lines at sys=90624/90638; ev1:
  111427 -> 111989 (gap562 ms, over312) at timer107.361 s, exactly around
  watch armed at sys=111565/111739.  Both prev/cur PCs are in our own
  eMMC path (`sdhost_xfer`/`ticks_now`) on thread c061e450, and the
  `is_scan_read` block reprograms sc[0]=sc[3]+250, so these are expected
  re-arm delays.  During the 1 ms window (108-121 s) there were no external
  gaps; max handler duration 8 ms (handler >5 ms=3, >50 ms=0).  So a long
  IRQs/FIQ-off critical section is ruled out.
  Stop at t=113.109 s; latest sample t=113.1074 s PC=0x80270c98 (main
  kernel HFS/VFS path, I/F enabled SPSR=0x20000c33, thread c06388b0);
  last 64 ms ring is active VFS/HFS/emmc work across threads with brief IRQ
  mode only, no panic, no forced reset, max_busy=50.  SHA record count47
  latest t=112.9714 s (136 ms before stop): PC=0x8050b400 in the same
  transform, thread c06365d0, SP=0xc040b9a0, r2=0x40 (64 blocks ≈4 KiB
  remaining), r5=0x86cd9040, data block is executable code; state at r4
  is **SHA-1 IV** (67452301/efcdab89/98badcfe/10325476/c3d2e1f0), so the
  transform we have been calling SHA-256 is actually the SHA-1 code-signing
  page-hash transform (the 0x428a2f98 constant belongs to an adjacent
  function).  SHA-1 finishes before the stop; var119 confirms same stage
  (lockdownd identity/no activation state 02:48:32, ps 5 snapshots ending
  MobileGestaltHelper PID27, backboardd apple-logo load, SpringBoard.log
  unchanged, no new files).
* Run 120 prep: controlled test of whether our raw-eMMC diagnostic writes
  are causing the freeze.  Rootfs unchanged; kernel only
  (`out/xnu-boot.img` sha256
  `62300640bfb463196eb3c1718dd98163ba362a71e097915b7f1acb1e28a867cf`).
  Periodic raw-eMMC persistence is disabled in both places: FIQ
  `fiq_maybe_persist()` is not called (FIQ 1 ms sampling/ring/SHA/gap
  capture still runs in RAM) and the end-of-strategy periodic
  `emmc_snapshot()` block is disabled (`if (0 && ...)`).  Panic entry and
  `exy_halt_restart` snapshot paths still write raw eMMC if a panic/halt
  occurs, and the critical `is_scan_read` GIC/SYSCNT arming block is
  unchanged.  If the system still stops at ~113 s, periodic raw-eMMC
  diagnostics are exonerated; if it survives past that point / reaches
  further startup, the diagnostics writes are the trigger and should be
  redesigned or removed.

* Run 120 result (var120 + stale diag120): disabling all periodic raw-eMMC
  diagnostic writes (FIQ persistence + strategy snapshots) did **not**
  prevent the stop.  var120 appended 5 ps snapshots, final snapshot has
  lockdownd 12, SpringBoard 14, lsd 15, backboardd 17,
  MobileInstallationHelper 25, distnoted 27, securityd 28,
  MobileGestaltHelper 29; lockdownd again reached identity check /
  no activation state (02:48:30) and configd/USB notify; backboardd
  apple-logo load 02:48:30; SpringBoard.log unchanged; no new files.
  diag120 is byte-equivalent to Run119 (expected: no periodic writes or
  panic snapshot).  Therefore the periodic raw-eMMC diagnostic writes are
  exonerated as the trigger.
* Run 121 prep: isolate whether the FIQ debug payload itself is causing
  the stop.  Rootfs unchanged; kernel only (`out/xnu-boot.img` sha256
  `98fd6c09512deb416f1c9f9f9ceb4dea32a4730f19a854585b2b10750669cb39`).
  The critical `is_scan_read` GIC/SYSCNT arming block is unchanged and
  `exy_dbg_watch` remains set, so ID63 FIQ still enters exy_debug_poll and
  re-arms SYSCNT every 250 ms, but all payload is disabled: no fiq_sample
  ring, no SHA/gap capture, no eMMC persistence, no fb status, no ID60
  counting (fiq_record_sample/fiq_maybe_persist remain compiled).  Panic
  entry and halt_restart snapshot paths remain active.  If the system now
  survives past ~113 s / progresses, the FIQ diagnostic payload is the
  trigger; if it still stops at the same stage, FIQ payload is exonerated
  and the remaining cause is the underlying kernel/HFS/eMMC/platform path.

* Run 121 result (var121 + stale diag121; logs pulled directly from TWRP
  recovery): with the FIQ payload completely disabled (only SYSCNT
  re-arm) the system still stopped at the same userspace stage.  var121
  appended 5 ps snapshots, final PIDs: lockdownd 12, SpringBoard 14,
  lsd 15, backboardd 18, containermanagerd 22, MobileInstallationHelper
  25, MobileGestaltHelper 27, securityd 28; lockdownd completed identity
  check / no activation state at 02:48:31 and configd/USB notify;
  backboardd reached apple-logo load 02:48:28-29; SpringBoard.log
  unchanged; no new files.  diag121 is byte-equivalent to Run119 (expected
  with no periodic writes and no panic snapshot).  So the FIQ diagnostic
  payload is exonerated as well; the stop is in the underlying
  kernel/HFS/eMMC/platform path.
* Run 122 prep: test whether a panic/halt occurred during eMMC activity
  but was missed because `emmc_snapshot()` refused to write when
  `emmc_io_busy` was set.  Rootfs unchanged; kernel only
  (`out/xnu-boot.img` sha256
  `89dc1255e42aaba60c2c6faea67e0ceb476e334a8749ae8e2b38c601d4f90102`).
  FIQ recording (1 ms ring, SHA/gap capture) is restored in RAM for panic
  snapshots, but periodic FIQ/strategy raw-eMMC persistence remains
  disabled (Run 120 exonerated).  `emmc_snapshot(force)` now, on the panic
  path, resets SDHOST if `emmc_io_busy`/`emmc_in_strategy` is set and
  writes the 512-byte header + console ring, plus the recent-ring, SHA
  and GAP sectors (base+8, +36, +37) so a panic during eMMC I/O is
  captured.  Panic entry metadata words 16..19 (count/arg0/LR/kind) will
  be persisted in header words 118..121.  If diag122 now appears with
  panic_count>0, a missed panic during eMMC I/O was the cause; if diag
  stays stale, panic/halt paths are exonerated.

* Run 122 result (var122 + stale diag122): the forced panic snapshot did
  not change diag122 (still byte-equivalent to Run119), so no panic entry
  or halt_restart occurred even with embedded eMMC state; panic_count
  remains 0.  var122 still reaches the same userspace stage: 5 ps
  snapshots, final securityd 28/MobileGestaltHelper 29, lockdownd
  identity check/no activation state at 02:48:32, backboardd apple-logo
  load, SpringBoard.log unchanged, no new files.  So panic entry and
  halt_restart paths are exonerated as well.
* Run 123 prep: trap the remaining non-panic terminal paths — the ARM
  sleep routine and the debugger spin.  Rootfs unchanged; kernel only
  (`out/xnu-boot.img` sha256
  `a2772b3567568e1926bbada37ba20a460cba1ed15e1a92e087af57e055011966`).
  HOOKS now replace `_ml_arm_sleep` (0x800be0ec, documented as ending in
  the `dsb; b .` loop at 0x800be220) and `_Debugger` (0x800c9d44) with
  `exy_ml_arm_sleep_hook` / `exy_debugger_hook` in `.drv`, which call
  `exy_panic_entry()` with sentinel arg0/kind 9 (`SLPS`) or 10 (`DBGR`)
  to force-write the diagnostic snapshot (including panic metadata words
  118..121) and then loop.  If diag123 changes with panic_kind=9 or 10,
  the stop is the kernel sleep/debugger path; if diag stays stale both
  are exonerated too.

* Run 123 result (var123 + stale diag123): neither `_ml_arm_sleep` nor
  `_Debugger` was called — diag123 stayed byte-equivalent to Run119 with
  panic_count=0/kind0, while var123 again reached the same userspace stage
  (5 ps snapshots, lockdownd identity/no activation state at 02:48:31,
  securityd/MobileGestaltHelper present, backboardd apple-logo load,
  SpringBoard.log unchanged, no new files).  So kernel sleep/system-debugger
  terminal paths are exonerated.
* Run 124 prep: test the XNU ARM idle loop / WFI path.  The idle loop at
  0x800bd2ec performs cache maintenance and calls the WFI helper at
  0x800c835c; the helper executes WFI (`0x800c838c`) once per idle pass.
  Since startup has continuously runnable work until the ~113 s point, this
  may be the first sustained idle/WFI entry; if WFI does not wake on this
  platform (or the idle path masks interrupts), the CPU would stop exactly
  like the observed freeze, with no panic/FIQ/logs.  Run 124 patches the
  WFI helper entry (0x800c835c, first 8 bytes) to `cpsie if; bx lr`,
  disabling WFI and ensuring IRQ/FIQ are enabled before returning to the
  idle polling loop.  Rootfs unchanged; kernel only
  (`out/xnu-boot.img` sha256
  `70424637105d684f29b2e7d3a4a9eeb767f7c912915808cfb9a10206b6a718ad`).
  If the system now survives past ~113 s / progresses, the idle WFI/wakeup
  path is the root cause; if it still stops, idle/WFI is exonerated too.

* Run 124 result (var124 + diag124): patching the WFI helper entry to
  `cpsie if; bx lr` changed the stop into a **captured panic** and repeated
  reboot loop (var124 appended 25 ps snapshots / 5 lockdownd boot starts,
  each reaching the same userspace stage and stopping at ~111.9 s).
  diag124 has panic_count=1, panic_kind=2 (the second panic entry
  0x80020f6c), caller LR=0x800ccb73 inside the exception-state panic
  builder at 0x800ccac0 (it loads saved registers and calls 0x80020f6c),
  with format string near 0x803c2c89 **"sleh_abort at interrupt context"**;
  latest FIQ sample at t=111.855 s was PC=0x800c5e3c inside
  `exy_set_decrementer` (shim timer hook), thread c04c88b0, SPSR=0x33;
  console also reached `FDISP swap=1/2 rows=1280`.  Thus a fatal abort in
  interrupt context was captured, but the new panic is likely an artifact
  of the overly invasive helper-entry patch (it enabled interrupts and
  skipped the WFI helper's delay/state sequence inside the idle critical
  section), not yet proof of the original stop cause.
* Run 125 prep: minimally neutralise only the WFI instruction itself,
  preserving the idle helper's delay loop and ACTLR/cache sequence.
  Rootfs unchanged; kernel only (`out/xnu-boot.img` sha256
  `5e4669d5de726450b132268bc2121c4c99483666a0a4cb51046eb46bd7333bf0`):
  replace the 4-byte ARM `wfi` at 0x800c838c (`03f020e3`) with NOP
  (`00f020e3`); remove the Run124 helper-entry cpsie/bx patch.  Panic
  entry/force snapshot, sleep/debugger hooks, and RAM FIQ recording remain.
  If the system now survives past ~113 s, WFI/halt is confirmed as the
  stop mechanism; if the same `sleh_abort at interrupt context` panic still
  appears, the panic is independent of the cpsie helper rewrite and the
  saved-state handler path needs decoding next.

* Run 125 result (var125 + stale diag125): the minimal WFI NOP fixed the
  global freeze.  `diag125` is byte-identical to `diag124` (same panic
  snapshot from the previous run, no new panic); the system survives well
  past the old ~113 s stop and stays alive (no reboot loop).  `var125`
  contains two appended boots (the last Run124 loop boot plus Run125); the
  Run125 boot reaches full SpringBoard startup: SpringBoard PID14 loads its
  loggers, app/icon metadata and Spotlight/UI constraints, then aborts at
  02:50:19 with uncaught `NSGenericException`, reason `Could not open
  database file at /var/mobile/Media/iTunes_Control/iTunes/MediaLibrary.sqlitedb`.
  backboardd logs `com.apple.springboard` disconnect, launchd respawns
  SpringBoard PID43 at 02:50:47, and it begins another startup cycle (pull
  ends at 02:51:00).  Root cause: `seed_var_skeleton()` created
  `Media/{DCIM,PhotoData,Photos}` but not `Media/iTunes_Control` (the
  stock rootfs skeleton is shadowed by md1).  Securityd's repeated
  `bug_type 109` "SQL DB ... corrupted, trying to recover" entries are
  simulated crash reports (same process launch times, keychain DB passes
  `PRAGMA integrity_check`) and are not process crashes.  So display/UI now
  runs to SpringBoard; the next blocker is the media-library crash loop
  preventing SpringBoard from completing startup and launching Setup.app.
* Run 126 prep: seed the missing media directories in
  `HorizonSetup::seed_var_skeleton()`: `Media/ApplicationArchives` and
  `Media/iTunes_Control/{iTunes,Music/F00,Artwork}` owned 501:501.  Rebuilt
  HorizonSetup CDHash `5b24849542681ce8679b5b38f9a66cff6e682df6`; previous
  `7e582fb16fa863ec4e752dbcb95f641a04be0989` is kept in
  `tools/iosbin/compat-trust-cache.txt`.  Rootfs backup
  `out/rootfs-j3-run125.hfsx` sha256
  `8932758827241d42083a7f58b1e0db19adf827c502137083f733f116f4507ecc`;
  updated `out/rootfs-j3.hfsx` sha256
  `3aee9dedb63ca61aeb338b76aacdd30aa2e040eb85b5263fbe971867ef13f062`,
  sparse SYSTEM diff 71 4 KiB blocks in 6 runs.  Kernel rebuilt with the
  new HorizonSetup CDHash plus compat hashes; WFI NOP retained at
  0x800c838c (`00f020e3`), layout top=0x81278000, rootdisk=0x81275000.
  New `out/xnu-boot.img` sha256
  `7efda20d6b7fae0a8bac0b8759f27a881d56ac2b3c8ef0b6ed4cf3d2181cc34f`.
  Expectation: SpringBoard completes startup and launches
  `com.apple.purplebuddy` (Setup.app); if MediaLibrary still complains,
  inspect its next exception.

* Run 126 result (latest pull overwrote `var125.img.gz`/`diag125.bin`;
  photo IMG_1235): `diag` is still byte-identical to Run124 (no new panic),
  and the photo shows the verbose console/black screen with launchd
  `PBBridgeSupport`/`RDSupport` path errors and repeated
  `launchd +85529 ... 0x3` assertions while SpringBoard respawns, matching
  the out-of/into-Apple-logo crash cycle (not Setup).  The new var boot
  confirms `HorizonSetup` created all `Media/iTunes_Control` directories,
  but `iTunes_Control/iTunes` is still empty and SpringBoard PID14 dies at
  02:50:19 with the same `NSGenericException` on
  `/var/mobile/Media/iTunes_Control/iTunes/MediaLibrary.sqlitedb`.
  Disassembly of `MusicLibrary` from the rootfs dyld cache explains why:
  `-[ML3DatabaseConnection open]` passes flags=2 (READWRITE, no CREATE);
  `_openWithFlags:` only ORs `SQLITE_OPEN_CREATE` and creates the directory
  for the shared default DB when `_daemonProcessInfo` is non-nil (set by
  `+[MLMediaLibraryService _setDaemonProcessInfo:]` in `medialibraryd`).
  SpringBoard's `connectionWillOpenDatabase:` calls `[ML3MusicLibrary
  validateDatabase]`, which uses `ML3DatabaseValidationClient` and XPC
  `com.apple.medialibraryd.xpc` to create/migrate the schema synchronously
  (`-validateDatabaseAtPath:withCompletionHandler:` waits before returning).
  Since `com.apple.medialibraryd.plist` was disabled, SpringBoard logged
  `Daemon connection invalidated` at 02:50:18, then `open` failed and threw.
  So the missing DB schema is created by `medialibraryd`, not by
  SpringBoard's own local connection.
* Run 127 prep: enable `com.apple.medialibraryd` (rename
  `com.apple.medialibraryd.plist.disabled` -> `.plist`) with
  `RunAtLoad=true` and stdout/stderr redirected to
  `/var/mobile/Library/Logs/medialibraryd.log`; keep the launchd whitelist
  otherwise minimal and add the plist to `tools/j3launchd.py` KEEP.
  Existing HorizonSetup directories are left as-is (the daemon creates and
  validates `MediaLibrary.sqlitedb` itself).  Rootfs backup
  `out/rootfs-j3-run126.hfsx` sha256
  `3aee9dedb63ca61aeb338b76aacdd30aa2e040eb85b5263fbe971867ef13f062`;
  updated `out/rootfs-j3.hfsx` sha256
  `2625c44e6e5e8009c1d382068e967e13bc9aae2649519020ed5c592163ff12bf`,
  sparse SYSTEM diff 103 4 KiB blocks in 12 runs.  Kernel unchanged from
  Run126 (`out/xnu-boot.img` sha256
  `7efda20d6b7fae0a8bac0b8759f27a881d56ac2b3c8ef0b6ed4cf3d2181cc34f`).
  Expectation: `medialibraryd` accepts SpringBoard's validation XPC, creates
  the schema, and SpringBoard finishes startup instead of aborting.

* Run 127 result (var127 + stale diag127): `medialibraryd` PID19 started
  and created `/var/mobile/Media/iTunes_Control/iTunes/MediaLibrary.sqlitedb`
  (405504-byte database plus WAL); SQLite `integrity_check` is ok with 94
  `sqlite_master` objects (0 item/container rows). SpringBoard PID14 no
  longer hits the MediaLibrary exception and remains in the final ps
  snapshot 817 alongside `medialibraryd` 19, DataMigrator 43,
  MobileGestaltHelper 45 and tccd 49; ps appended 21 snapshots starting at
  797 and UI caches generated through ~02:53:01 uptime. The Run 127 portion
  of `SpringBoard.log` has no `Terminating` and ends at 02:50:27 with
  `lockdown didn't have a ActivationState value set.`; however at 02:50:26
  it logs `PUIProgressWindow initWithOptions: 0 contextLevel: 0 appearance: 0`
  and `apple-logo@2x~iphone.png`. This is the reset/wipe progress UI, not
  Setup Assistant.
* Static analysis of the reset path: the only SpringBoard xref to
  `PUIProgressWindow` is inside `-[SBSyncController _delayedBeginReset]`,
  reached from `-[SBSyncController beginResetting:]`; the only caller of
  `beginResetting:` is `-[SBResetManager beginReset]`; the only callers of
  `beginReset` are `-[SpringBoard wipeDeviceNow]` and the entitlement-gated
  `__SBXXDataReset`. `wipeDeviceNow` is called only from
  `-[SBDeviceLockController _wipeDevice]`, which checks UIApp `sessionType`
  and otherwise schedules `wipeDeviceNow` immediately; `_wipeDevice` is the
  `SBFDeviceLockController deviceLockModelRequestsDeviceWipe:` delegate
  target. Model selection in `SBFDeviceLockController init` calls
  `+_selectDeviceLockModel`, which queries `MGGetBoolAnswer(@"HasSEP")`:
  true selects `SBFDeviceLockModelSEP`, otherwise
  `SBFDeviceLockModelJournaledDefaults`. `SBFDeviceLockModelSEP` requests a
  wipe when keybag state `fa` (failed attempts) reaches `maxFailedAttempts`
  (10 only if `isDeviceWipeEnabled`, otherwise -1, or an MC profile value).
  `SBFDeviceLockModelJournaledDefaults` loads `_pendingWipe` from
  `[[SBSecurityDefaults alloc] init] isPendingDeviceWipe`. In
  `SBSecurityDefaults _bindAndRegisterDefaults`, `pendingDeviceWipe` binds
  to `SBFDeviceLockPendingWipe` with nil default and `deviceWipeEnabled`
  binds to `SBDeviceWipeEnabled` with default NO. var127 has neither key and
  no `LockoutStateJournal.plist`; `/private/var/keybags` has no files. The
  runtime `HasSEP` answer, selected model, keybag state and why the wipe
  request fires (~02:50:26 in both Run 126 and Run 127) therefore need
  direct runtime capture rather than more seed guesses.
* Run 128 prep: add a temporary diagnostic dylib
  `tools/iosbin/j3probe.c` (built by `tools/iosbin/build_probe.sh`) and
  inject it only into SpringBoard via
  `EnvironmentVariables: DYLD_INSERT_LIBRARIES=/usr/lib/libj3probe.dylib` in
  `com.apple.SpringBoard.plist`. The probe logs to
  `/var/mobile/Library/Logs/j3probe.log` and hooks model selection
  (`SBFDeviceLockController +_selectDeviceLockModel` + `HasSEP`),
  `SBFDeviceLockController deviceLockModelRequestsDeviceWipe:`,
  `SBDeviceLockController -init/_wipeDevice/_keybagLockStateChangedTo:`,
  `SpringBoard -wipeDeviceNow`, `SBResetManager -beginReset`,
  `SBSyncController -beginResetting:`,
  `SBFDeviceLockModelJournaledDefaults` load/evaluate-pending-wipe, and
  `SBFDeviceLockModel{SEP,EducationalMode} _refreshStateForMkbState:notify:`;
  it logs `SBSecurityDefaults` getter values and stacks relative to the
  SpringBoard load base. Rootfs backup `out/rootfs-j3-run127.hfsx` sha256
  `2625c44e6e5e8009c1d382068e967e13bc9aae2649519020ed5c592163ff12bf`;
  updated `out/rootfs-j3.hfsx` sha256
  `826a89667e1c9f60c26f4f70f0b43b7dc426e5b37fca71bf6cb57c1a03c0d094`
  (sparse diff 108/515971 4 KiB blocks in 24 runs). New dylib
  `/usr/lib/libj3probe.dylib` sha256
  `bba6f8e70f88de4e322190f2c4093a1f4cca4c4bc060040a3691f8a0bb2134c7`,
  CDHash `90168f4216d7c47e44cf4d651028de032fa4f295`; SpringBoard plist
  remains binary root:wheel 0644 and kernel is unchanged from Run 126/127
  (`out/xnu-boot.img` sha256
  `7efda20d6b7fae0a8bac0b8759f27a881d56ac2b3c8ef0b6ed4cf3d2181cc34f`).
  Existing periodic ps diagnostic remains active. If `j3probe.log` appears,
  its `selectModel`, `HasSEP`, `securityDefaults_*`, `sep_state_dict`/`jd_*`
  and wipe-request stack lines will identify the model and trigger; if it
  never appears, dyld ignored the inserted library and the next step is a
  non-env injection or a less invasive SpringBoard patch.

* Run 128 pull check (var128): `var128` is the **same boot continued**
  from Run 127, not a fresh Run 128 boot: `SpringBoard.log` bytes are an
  exact prefix of var128 (115938 -> 148050), SpringBoard is still PID14
  (same boot line/pointers), and no `/var/mobile/Library/Logs/j3probe.log`
  exists. Therefore the injected probe did not execute yet (rootfs not
  booted/rebooted into the Run 128 image). The extra ~4 minutes of the same
  boot (ps snapshots 818..840, final PID 52 tccd) still give useful data:
  SpringBoard stays alive and reaches lock-screen setup-mode state
  (`ISRootSettings_10.plist` missing 02:52:57; `Can't show lock screen
  camera grabber! ... isUserFullySetUp: 0, userSetUpExplanation: "In setup
  mode"` at 02:53:27 and 02:54:12), a second `PUIProgressWindow` init at
  02:54:03, `_UIGraphicsDrawIntoImageContextWithOptions: cannot draw into
  NULL context` at 02:54:53, and `UITextEffectsWindow`/`UIInputSetContainerView`
  constraint logs at 02:54:56; still no Setup.app `purplebuddy` process in
  ps and no `com.apple.purplebuddy.plist`/sentinel. `keybagd.log.0` now has
  repeated `Could not open /private/var/keybags/systembag.kb: No such file
  or directory` / `KBLoadLoadKeyBagFile: Unable to load keybag: -1` at
  02:52:59, 02:53:07 and 02:53:13; `/private/var/keybags` remains empty.
  Next step is to actually apply the Run 128 SYSTEM diff, reboot to a new
  boot, and pull the fresh var image; the probe log should then identify
  the wipe model/HasSEP and trigger.

* Run 128 result (var129): a fresh boot did occur (SpringBoard.log grew
  from 148050 to 172085 bytes and has a new logger block at line 1577),
  but `/var/mobile/Library/Logs/j3probe.log` is still absent. Therefore
  `DYLD_INSERT_LIBRARIES` in SpringBoard's launchd plist did not get the
  dylib loaded (launchd/dyld ignored or stripped it for SpringBoard).
  The new boot still reaches SpringBoard PID14 (ps final snapshot has
  SpringBoard 14, medialibraryd 19, tccd 48/49, no Setup.app) and logs
  `PUIProgressWindow initWithOptions: 0 ... apple-logo@2x~iphone.png` at
  02:50:28, i.e. the wipe/reset path still takes over. Screen report:
  errors over the apple logo, then a glitched apple logo, never reaching
  the lock screen. `keybagd.log.0` continues to show the missing
  `/private/var/keybags/systembag.kb` errors.
* Run 129 prep: stop relying on environment injection and add a temporary
  `LC_LOAD_DYLIB /usr/lib/libj3probe.dylib` command to SpringBoard's
  Mach-O header via `tools/iosbin/patch_sb_probe.py`. The patch inserts the
  load command before `LC_CODE_SIGNATURE`, preserves SpringBoard's original
  11604-byte entitlements, and ad-hoc re-signs it with identifier
  `com.apple.springboard` and the same `tools/codesign.py`. Patched
  SpringBoard sha256
  `e3a3c98f15b884dc52ed79cdf4cad96f331e44788504f63a2cbc43508a681209`,
  CDHash `ed671ffbc3a2280892f64a503157246d2ef33a96`; entitlements sha256
  `4ef0c1e082cc7a636e451e3020871fbf3fe02bf0ced2ed20072c95070932c2e8`.
  Backup of the Run128 rootfs: `out/rootfs-j3-run128.hfsx` sha256
  `826a89667e1c9f60c26f4f70f0b43b7dc426e5b37fca71bf6cb57c1a03c0d094`.
  Updated `out/rootfs-j3.hfsx` sha256
  `c7a36eae346634905bfa0f4915da42996e8a9ee032975c1cb88b8eefc39a60aa`
  (sparse diff vs run127: 149/515971 blocks in 35 runs; vs run128:
  45 blocks in 15 runs). `/usr/lib/libj3probe.dylib` and kernel unchanged.
  Flash the diff against `out/rootfs-j3-run127.hfsx` so the update also
  covers a device that still has Run127 SYSTEM; expect `j3probe.log` with
  `selectModel`/`HasSEP`/`securityDefaults_*`/wipe stack lines on the next
  boot.

* Run 129 result (var131): the Run129 rootfs was flashed (device SYSTEM
  matched the patched image), but SpringBoard no longer starts: ps snapshots
  860..875 have no SpringBoard PID, and no `j3probe.log` appears. A frame
  from the user's video (`IMG_1240.mov`) shows the exact console error:
  `int _validateCodeDirectoryHashInDaemon(const char *, off_t, uint8_t *, int, int *): no registered daemon port`
  followed by launchd `com.apple.SpringBoard` exiting due to signal
  `Killed: 9` every 5 seconds. The kernel (AMFI) rejects the modified
  SpringBoard because its new CDHash is not in the AMFI trust cache and
  `amfid`/`com.apple.MobileFileIntegrity` is among the disabled daemons
  (original Apple-signed binaries did not need the daemon). The screen
  errors/glitched logo are this launchd/SpringBoard kill loop.
* Run 130 prep: add both temporary CDHashes to the kernel AMFI trust cache:
  patched SpringBoard `ed671ffbc3a2280892f64a503157246d2ef33a96` and
  `/usr/lib/libj3probe.dylib`
  `90168f4216d7c47e44cf4d651028de032fa4f295`. Added
  `tools/iosbin/probe-trust-cache.txt` and made the `Makefile xnu` target
  pass it to `mkxnu_j3.py --trust-cache` when present. Rebuilt kernel
  `out/xnu-boot.img` sha256
  `4ceb8a381666d52afab170720acbb0886bf653ab9ca36ccf6bd74c76d07d3924`
  (`xnu_flat.bin` sha256
  `ffc43cfa088875f9b3449cd13552a33e4e99413dac21607ef0fa4a2aabc91254`;
  trust hashes verified present in the flat image; layout top=0x81278000,
  rootdisk=0x81275000 unchanged). Rootfs unchanged from Run129
  (`out/rootfs-j3.hfsx` sha256
  `c7a36eae346634905bfa0f4915da42996e8a9ee032975c1cb88b8eefc39a60aa`);
  only KERNEL needs flashing (user runs the TWRP command), then reboot and
  pull the next var image. Expect SpringBoard to start, load the probe
  dylib, and produce `/var/mobile/Library/Logs/j3probe.log`.

* Run 130 result (var132): with the new kernel trust cache, SpringBoard now
  starts under the patched binary (ps snapshots 876..885 show PID14), so the
  AMFI `_validateCodeDirectoryHashInDaemon` kill loop is fixed. However the
  new boot still does not reach Setup: SpringBoard.log stops at 02:49:18,
  backboardd logs `System app "com.apple.springboard" has disconnected` at
  02:49:24, and the next boot is never reached. The v1 probe created
  `/var/mobile/Library/Logs/j3probe.log` but it is 0 bytes (writes from
  SpringBoard's sandbox did not land), and no `[probe]` markers appeared.
  Video `IMG_1241.MOV` shows the console assertion
  `launchd + 85529 [083E000D-4C31-3B98-A2C4-6FADB4D1940F]: 0x3` (image UUID
  is `/sbin/launchd`) during this stop. The exact cause of the
  SpringBoard/launchd stop is not yet proven; the v1 probe's file writes
  failed and its `NSThread callStackReturnAddresses` stack logging is a
  suspect, so the diagnostic is being replaced.
* Run 131 prep: rewrite `tools/iosbin/j3probe.c` to log directly to inherited
  stderr fd 2 (already redirected by launchd to
  `/var/mobile/Library/Logs/SpringBoard.log`) using raw `write(2)` calls,
  with no file open, no `snprintf`, and no `NSThread` stack capture. The
  probe now emits `[J3P]` markers around constructor/hook installation,
  model selection, `SBDeviceLockController init`, wipe-request/wipe/reset
  hooks, JournaledDefaults load/evaluate (`_pendingWipe` byte reads) and
  SEP/EducationalMode keybag state (`fa`/`sw`/`boff`/`ls`). New probe
  binary sha256 `29fef5ffbbfc5f418c5088e4ac97d93bce823b5a69cff4c1618c5996e461c705`
  CDHash `9db30c09d2f13ca8ac86227a2599b184ba5a482b`; updated
  `tools/iosbin/probe-trust-cache.txt` with the new dylib CDHash (patched
  SpringBoard CDHash remains
  `ed671ffbc3a2280892f64a503157246d2ef33a96`). Rootfs backup
  `out/rootfs-j3-run130.hfsx` sha256
  `c7a36eae346634905bfa0f4915da42996e8a9ee032975c1cb88b8eefc39a60aa`;
  updated `out/rootfs-j3.hfsx` sha256
  `6b7bfa06817e61330f9cc7ecc7d548d8f2b1a7b78820e273dc6a521bae78cb00`
  (diff vs run130: 42/515971 blocks, 17 runs). Rebuilt kernel
  `out/xnu-boot.img` sha256
  `428e3d7ff1ff5e3ae267cd5a63bd517580adf0a068fa2929b27dfafe083cc170`;
  trust hashes verified in `out/xnu_flat.bin` sha256
  `4ac15279dab74cb30e57354b7574c6efe311388d90eea224779518a038d54dcf`.
  Next boot needs only the 42-block SYSTEM diff and the new KERNEL image;
  probe output should appear inline in `SpringBoard.log` as `[J3P]` lines.

* Run 131 result (var133): the stderr-logging probe works. `SpringBoard.log`
  now contains `[J3P]` markers (lines 1923..2065): all 12 hooks installed,
  `sb_init enter`, `selectModel result cls=SBFDeviceLockModelJournaledDefaults`
  (so `HasSEP` false on this port), `JD_LOAD enter/exit pendingWipe=0`,
  `JD_EVAL enter/exit pendingWipe=0`, and `sb_init done`. All
  `SBSecurityDefaults` getters queried by the probe returned nil
  (`isPendingDeviceWipe=nil`, `isDeviceWipeEnabled=nil`, etc.); nil boolValue
  is false. No wipe/reset hook fired yet, because the new boot's
  `SpringBoard.log` ends at 02:50:14 — about 12 s before the wipe progress
  path appeared in every earlier boot (02:50:26/02:50:28). The var image was
  therefore pulled too early to capture the trigger. SpringBoard is alive
  through the last ps snapshot (899). Video `IMG_1242.mov`/photo
  `IMG_1244.HEIC` show the console messages
  `Failed to bootstrap path: path = /System/Library/PrivateFrameworks/BridgePreferences.framework/BridgePreferences, error = 2: No such file or directory`
  and `launchd + 85529 [083E000D-4C31-3B98-A2C4-6FADB4D1940F]: 0x3` around
  02:49:02-02:49:05, but SpringBoard continues well past that point.
* Run 132 prep: no code/rootfs/kernel change; reboot the already-flashed
  Run131 image (rootfs sha256
  `6b7bfa06817e61330f9cc7ecc7d548d8f2b1a7b78820e273dc6a521bae78cb00`,
  kernel sha256
  `428e3d7ff1ff5e3ae267cd5a63bd517580adf0a068fa2929b27dfafe083cc170`),
  let it run at least 3 minutes (or until the screen changes to the
  glitched apple logo/wipe progress), then boot TWRP and pull the next var
  image. Expect `[J3P]` `WIPE_REQ`/`SB_WIPE`/`WIPE_NOW`/`BEGIN_RESET` or
  `BEGIN_RESETTING` lines revealing the actual trigger.

* Run 132 result (var134): var134 contains **two probe boots** in the
  raw image (`[J3P] sb_init done ret=0x18882820` and `ret=0x18882200`).
  The latest boot's `j3ps.log` snapshot group (898..919) shows SpringBoard
  PID14 alive through the final pull at ~3 minutes, alongside medialibraryd
  19, DataMigrator 43, MobileGestaltHelper 45, tccd 49 and ps 52. There is
  still no `Setup.app`/`purplebuddy` process and no Setup screen.
  Earlier boot records in the same var image do show SpringBoard dying with
  `NSGenericException: Could not open database file at
  /var/mobile/Media/iTunes_Control/iTunes/MediaLibrary.sqlitedb` (PID14
  thread 560/446/509) and respawning as PID43/PID46, confirming the
  MediaLibrary failure is boot-state dependent rather than fixed by simply
  leaving the daemon enabled. The raw image also holds a SpringBoard
  `PUIProgressWindow initWithOptions: 0` record at 02:50:28 in the latest
  PID14:272 log block, but the probe emitted no `WIPE_REQ`/`SB_WIPE`/
  `WIPE_NOW`/`BEGIN_RESET`/`BEGIN_RESETTING` markers, so the old
  "wipe progress" interpretation is not confirmed. Mounted/fsck'd
  `SpringBoard.log` is truncated at 02:50:00 because the var HFS+ catalog/
  extent state is inconsistent after the forced TWRP pull; raw carving is
  required for the tail of the serial log.
  Static analysis for the next blocker: `-[SpringBoard
  _transitionToBootDestination:]` checks `-[SBSetupManager isInSetupMode]`
  and has a dedicated "transitioning at boot to Setup" branch.
  `-[SBSetupManager updateInSetupMode]` derives setup mode from
  `BYSetupAssistantNeedsToRun()` (SetupAssistant.framework), which checks
  `com.apple.purplebuddy.notbackedup` `SetupDone`, ManagedConfiguration
  `shouldShowSetupAssistant`, managed-Apple-ID login state and mini-buddy
  prefs. `SBLockScreenManager` also has `-_maybeLaunchBuddyForcingCheckIfNotBricked:`.
  Since setup prefs are absent but Setup.app never launches, the exact
  branch/return values need runtime capture.
* Run 133 prep: extend `tools/iosbin/j3probe.c` with setup/buddy and
  MediaLibrary diagnostics (no behavior changes): hooks for
  `SBSetupManager updateInSetupMode/isInSetupMode/_setInSetupMode:`,
  `SBApplicationController setupApplication`,
  `SBLockScreenManager activationChanged:/_maybeLaunchBuddyForcingCheckIfNotBricked:`,
  `SpringBoard applicationDidFinishLaunching:`,
  `_performDeferredLaunchWork`, `_transitionToBootDestination:` and
  `launchApplicationWithIdentifier:suspended:`, plus (when the classes are
  loaded) `ML3MusicLibrary connectionWillOpenDatabase:` and
  `ML3DatabaseConnection open/_openWithFlags:/_handleConnectionErrorWhileOpening:/_databaseFilesAreWritable/_databaseFileExists`.
  New probe dylib sha256
  `84ac02c578b6b8dc7d322c387b7b4e878f5b5eecff15f3ad01bad0fda2e0ee9a`,
  CDHash `932521ac3e96bf7388b6fd6ee2b301f85ca976a0`; updated
  `tools/iosbin/probe-trust-cache.txt`. Rootfs backup
  `out/rootfs-j3-run132.hfsx` sha256
  `6b7bfa06817e61330f9cc7ecc7d548d8f2b1a7b78820e273dc6a521bae78cb00`;
  updated `out/rootfs-j3.hfsx` sha256
  `b0c724ccf074a0343cd85aba4a86630ad4b94d6d9a0cfae4f049f2c1b09ec317`
  (only `/usr/lib/libj3probe.dylib` replaced; SYSTEM sparse diff 57/515971
  4 KiB blocks in 10 runs including HFS metadata). Rebuilt kernel
  `out/xnu-boot.img` sha256
  `10f826c0bc1f08733ee966b9f6cc7ab3e0ef34a426134b963830192e383e6aa3`
  (`out/xnu_flat.bin` sha256
  `134e0e52ae3279fc5e18b8ce96958d98d64d2195f4da0289eace4a3f29e196bf`);
  new trust hashes verified present in the flat image. Next boot needs
  the new KERNEL image and the 57-block SYSTEM diff; expect `[J3P]`
  `SETUP_UPDATE/SETUP_IS/SETUP_SET/SETUP_APP/TRANSITION_BOOT/PERFORM_DEFERRED/LAUNCH_APP`
  lines (and `ML3_*` lines if MediaLibrary open fails) in `SpringBoard.log`.

* Run 133 result (var135): the setup probe identified the blocker.
  `updateInSetupMode` returns 1, `setupApplication` returns
  `com.apple.purplebuddy`, and `_transitionToBootDestination:` is entered at
  ~02:50:27 but never logs its exit; the last SpringBoard line is 02:51:52.
  In that method's boot-to-Setup block (SpringBoard `0x13918`), the block
  argument is 0 on a normal boot, so it calls `lockUIFromSource:7
  withOptions:` (`0x13c26`) *before* requesting the Setup transition
  (`0x13d06`). MediaLibrary/BTM/NotificationCenter activity after 02:50:36
  fits lock screen construction. In the longer var128 boot, SpringBoard was
  still logging lock screen work at 02:54:12 with no Setup process.
  Ruled out: data migration (backboardd logs `Migration complete` after
  5-6 s) and the wipe theory (no reset hook fired; `PUIProgressWindow` is
  also used by SpringBoardUIServices, so it does not imply a reset).
* Run 134 prep: `tools/iosbin/j3probe.c` now skips only that lock call
  (source 7, inside `_transitionToBootDestination:`, in setup mode, Setup.app
  found). SpringBoard's own argument=1 branch makes the same transition
  request without locking. New markers: `LOCK_UI`, `REQUEST`,
  `PROC_WILL_LAUNCH`, `PROC_DID_LAUNCH`, `PROC_EXIT`, with `t=` seconds.
  Dylib sha256
  `ad2e6f80e5c9c461563651e16c6ad0908185438ae782e91ed6f352378c9e4b8f`,
  CDHash `3365608ae340000841e967c35cd831e7453736cd` (Run133 hash kept in the
  trust cache too). Rootfs backup `out/rootfs-j3-run133.hfsx` sha256
  `b0c724ccf074a0343cd85aba4a86630ad4b94d6d9a0cfae4f049f2c1b09ec317`;
  updated `out/rootfs-j3.hfsx` sha256
  `219c5456e002d361c643e3139f48a67c44db4aff0dc2b6593c0aff7865ae512c`
  (32 4 KiB blocks in 9 runs). Kernel `out/xnu-boot.img` sha256
  `1ff5aa444b21679912684a4c87a4ed37f154790a1f9af4bd6adbc9ec5fc41a24`
  (trust cache is the only input changed). Not yet booted; rootfs fsck not
  run. Flash KERNEL before SYSTEM. Expect `LOCK_UI skipped`, then
  `REQUEST` and `PROC_WILL_LAUNCH id=com.apple.purplebuddy`.

* Run 134 result (var136): **Setup.app launches.** `LOCK_UI skipped` at
  02:50:31, `_transitionToBootDestination:` now returns (02:52:09), and
  `ps` shows `/Applications/Setup.app/Setup` as PID53 and later PID67. Both
  are killed by FrontBoard: `com.apple.purplebuddy failed to launch after
  20.00s (launchIntent: foreground-interactive)` at 02:52:39 and 02:55:03.
  Setup is `Rs` (runnable) in all four ps snapshots, which suggests slow
  rather than deadlocked, but does not prove it. 20.00 s equals the fixed
  `-[SBApplication watchdogExtension]` for Setup, so the scaled base time is
  probably 0 here (missing MobileGestalt scale; not confirmed).
* Run 135 prep: the probe dylib hooks `-[FBApplicationProcessWatchdogPolicy
  watchdogIntervalForProcess:eventContext:]` and raises launch, scene-create
  and scene-update limits (events 1-3) to 600 s for all apps; exit
  watchdogs (event 4) and negative "no watchdog" results are unchanged. The
  periodic ps job now also prints CPU `time`. Dylib CDHash
  `852464eab7641835f991f7f6a665d15e412fe99c` added to the trust cache.
  Rootfs backup `out/rootfs-j3-run134.hfsx` sha256
  `219c5456e002d361c643e3139f48a67c44db4aff0dc2b6593c0aff7865ae512c`;
  updated `out/rootfs-j3.hfsx` sha256
  `85d605eb199535ca0d4ba772f4f9f68c10a2e795143abb997436f7bb55063724`.
  Kernel `out/xnu-boot.img` sha256
  `234a3a2e0bf234c5dff4b3ac682b48e786b6d2be4b93e8dfd8583e09e2689501`.
  Not yet booted. Flash KERNEL before SYSTEM; run at least 10 minutes.

* Run 135 result (var137): the 20 s kill is gone. `WATCHDOG raised` for Setup,
  `PROC_DID_LAUNCH id=com.apple.purplebuddy` at 02:53:41, no new `PROC_EXIT`,
  and Setup (PID54) is still alive in the last ps snapshot with 1:02 CPU and
  rising. The screen stayed on the Apple logo. From about 02:55 to the end of
  the log SpringBoard repeats a cycle about every 16 s: with no CommCenter every
  CoreTelephony query fails, `-[SBTelephonyManager _serverConnectionDidError:]`
  schedules `SBTelephonyDaemonRestartHandler`, which repeats the queries and
  status bar/lock screen updates and fails again (call stacks symbolicated,
  slide 0x76000). Between ps snapshots 44 and 63 SpringBoard used about 139 s
  CPU and Setup about 21 s. SpringBoard dismisses the logo from
  `-[SBToAppsWorkspaceTransaction _didComplete]`; whether that ran in Run 135
  was not logged, so CPU starvation is the likely cause, not a proven one.
* Run 136 prep: the probe dylib replaces `_serverConnectionDidError:` with a
  log-once stub, so the retry is never scheduled (remove it if CommCenter is
  ever enabled). It also logs the transition steps (`TX_*`), logo dismissal
  (`OVERLAY_*`) and `WORKSPACE_WATCHDOG`. Dylib CDHash
  `1a3777b14db8e1905180f8df3e576bf53121d943` added to the trust cache.
  Rootfs backup `out/rootfs-j3-run135.hfsx` sha256
  `85d605eb199535ca0d4ba772f4f9f68c10a2e795143abb997436f7bb55063724`;
  updated `out/rootfs-j3.hfsx` sha256
  `f27b484acf484181e77537da4f6f6cae23caad7cac6258cb66a213e45fb9048f`.
  Kernel `out/xnu-boot.img` sha256
  `3f65e6782cc3819c7b7bbe72b2c0997125086836692d4994ec97c289022339f9`.
  Not yet booted. Flash KERNEL before SYSTEM.

* Run 136 result (var138, IMG_1246/1247): the telephony retry loop is gone, but
  the logo stayed. FrontBoard killed Setup (PID53) at 03:03:12:
  `com.apple.purplebuddy failed to scene-create after 568.00s (launch took
  32.00s of total time limit 600.00s)`, i.e. by our own Run 135 limit; launch
  and scene-create share one budget. The transition reached `TX_BEGIN_ANIM`
  (02:53:43) and only got `TX_DID_COMPLETE` after the kill. No `OVERLAY_*`
  marker was logged. **Correction to Run 135:** the telephony loop was not the
  main CPU user. SpringBoard still used about 331 s between ps snapshots 85 and
  129 and Setup about 57 s, with nothing in the log during that time. Cause
  unknown. The photos show shim console text (`watch armed`, launchd messages)
  drawn over the UI framebuffer; the console also clears the whole panel when it
  wraps, so the black screen at about 15 minutes is probably the console, not iOS.
* Run 137 prep: (1) launch/scene limit raised from 600 s to 7200 s; (2) the shim
  console stops drawing at the first display swap (RAM log only) and
  `exy_panic_entry` turns it back on; (3) CPU sampler in the probe dylib: every
  4 s it logs the stacks of running threads as `[J3S]` lines. Setup.app now also
  loads the dylib (sampler only, no hooks) and logs to
  `/var/mobile/Library/Logs/J3Setup.log`; `patch_sb_probe.py` gained `--ident`.
  CDHashes added: dylib `5de2bbb117fc604630233a9625bcd5d0c1ff68a2`, Setup
  `0658e03802d123c6ceb025fa5058559cd5c702a0`.
  Rootfs backup `out/rootfs-j3-run136.hfsx` sha256
  `f27b484acf484181e77537da4f6f6cae23caad7cac6258cb66a213e45fb9048f`;
  updated `out/rootfs-j3.hfsx` sha256
  `c037e3dc96898365176409cd9d7ea7e5fe14fb0ec6f3ff6298aaf4c76b51d428`.
  Kernel `out/xnu-boot.img` sha256
  `df54a2d61d623d659add17444f96d9c1c06023ccdbd6293d279cdb483171db0e`.
  Not yet booted. Flash KERNEL before SYSTEM.

* Run 137 result (var139, IMG_1250, IMG_1251.mov): two boots, neither reached
  the logo. Not caused by the Run 137 code as far as the evidence shows:
  `HorizonSetup fsck status=0x800` (exit 8, uncorrected errors), then
  `mount_hfs: Invalid argument`, `mount status=0x100`. var was not mounted, so
  lsd and backboardd failed with 0x1e (EROFS) and containermanagerd looped on a
  sandbox denial. var139's volume header has the inconsistent bit set
  (0x80004000) and lastMountedVersion `fsck`; var has no journal and every run
  ends with a forced power-off. The sampler and quiet console are still untested.
* Recovery plan: restore var from `var137.img.gz`, the state Run 136 started
  from, which the on-device fsck repaired and mounted.
* var restore (done and verified, before the third Run 137 boot): the damaged
  var was saved first as `var140.img.gz`, then 1964 4 KiB blocks (8.0 MB, 300
  runs) were written to userdata and read back identical to `var137.img.gz`
  (image sha256 starts `16bc8ae48ac5f7a0`). KERNEL and SYSTEM were not touched.
  `tools/restore_var.sh` is the reusable version of the script that was used.
  Proven: the blocks on userdata match. Not proven yet: that this var mounts
  again; expect `HorizonSetup mount status=0x0`.
* **Status: Run 137's new code (7200 s limit, quiet console, CPU sampler,
  patched Setup.app) is UNTESTED.** Both boots so far failed before reaching it.
  The third boot was started with the restored var; result pending. The cause of
  the var damage is a likely explanation (forced power-off while writing), not
  a proven one.

## Run 137, third boot (restored var): SpringBoard is starving Setup

The var restore worked: var mounted, the Apple logo appeared and the Run 137 code ran for
about 24 minutes. The pulled var has no inconsistency flag and its catalog parses cleanly.

**Proven**
- The 2 h launch limit works: Setup was not killed. SpringBoard still logged no
  `TX_DID_COMPLETE` and no `OVERLAY_*`, so the logo was never dismissed.
- Setup runs. Its main thread was sampled in its launch code (status bar, images, WebKit init).
- In the second half of the process list, CPU time was SpringBoard 134 s, Setup 39 s,
  MobileMail 15 s, backboardd 8 s, launchd 8 s.
- 683 of 2261 samples were image cache threads in `mkstemp`'s `open()`. They were runnable, and
  several were released together at t+295 s.
- Most of the other samples are XPC connection set-up and teardown. Those with a named owner are
  `MCProfileConnection` (`profiled`) and `IDSDaemonController` (`identityservicesd`). Both
  services are disabled on this port, so each connection fails at once and is retried without a
  delay. This is the same kind of loop as the telephony one stopped in Run 136.

**Still a guess**
- That the `mkstemp` threads are only starved of CPU, not stuck in the kernel.
- That Setup will finish launching once the loops stop. The end of its log was lost in the
  power-off, so what it was doing after t+336 s is unknown.

## Run 138: stop the profiled and identityservicesd reconnect loops

- `j3probe.c`, in SpringBoard and Setup: `-[MCProfileConnection _createAndResumeXPCConnection]`
  and `_createAndResumePublicXPCConnection` do nothing. Only the invalidation handlers use them.
- `-[IDSDaemonController _connectToDaemonWithLaunch:services:commands:capabilities:]` and
  `blockUntilConnected` return at once, as Apple's code does when `isNonUIInstall` is set.
- Sampler: every 8 s instead of 4 s, always includes the main thread, and flushes the log every
  fourth sample so that less is lost in the power-off.
- Other processes that use these frameworks (MobileMail, for example) are not changed.
- Markers to look for: `MC_RECONNECT skipped`, `MC_RECONNECT_PUBLIC skipped`,
  `IDS_CONNECT skipped`, then `TX_DID_COMPLETE` and `OVERLAY_DISMISS`.
- dylib CDHash `50ddee3df68423d8d17eaf6717bf05e01f307eef`; boot.img sha256 `2ecb3be4…d64084`;
  rootfs sha256 `abdb4691…7d474c`. Host tests 13/13.

### Run 138 result (var142): loops stopped, Setup waits for accountsd

The screen stayed on the Apple logo for the whole run (about 30 minutes). var mounted and is
healthy.

**Proven**
- Both reconnect stops work (`MC_RECONNECT*` and `IDS_*` markers). Between one third of the way
  through the process list and the end, SpringBoard used only 12 s of CPU.
- Setup is no longer short of CPU time. It stopped at 26 s of CPU because its main thread was
  blocked: 158 samples in a row, from 75 s after launch to the end of the log, are in
  `-[SetupController run]` -> `aa_primaryAppleAccount` ->
  `-[ACAccountStore accountTypeWithAccountTypeIdentifier:]` -> semaphore wait.
- `com.apple.accountsd` is disabled on this port, and `+[ACDispatchCerberus
  waitOnSemaphore:withTimeout:]` ignores its timeout, so nothing ends the wait.

**Still a guess**
- That Setup draws its first screen once it is past this call. `run` goes on to use Wi-Fi,
  telephony, location and other services, and any of them could block as well.

## Run 139: limit Setup's waits for disabled services

- Setup.app only: `ACDispatchCerberus` waits at most 2 s. The caller then gets nil, and
  `-[SetupController run]` has a branch for having no account.
- Setup.app only, safety net: if the main thread is in the same endless `dispatch_semaphore_wait`
  for four samples (about 32 s), the sampler signals that semaphore and logs it.
  It does not cover waits of other kinds (mach messages, dispatch groups, locks).
- Markers in `J3Setup.log`: `UNSTICK ready=1`, `AC_WAIT timed out`, `SEM_STUCK signalled`.
- dylib CDHash `0591688121f3739b2f6f2abc0bf696e52fd98b52`; boot.img sha256 `8a6be447…cc04f4`;
  rootfs sha256 `cdb1ef96…f52b41`. Host tests 13/13.

### Run 139 result (var143): the Setup "Hello" screen is on the display

**Milestone.** About 14 minutes after the reboot the Apple logo went away and Setup's Hello screen
appeared, not stretched and with no visible faults, changing language very slowly. Reported by the
user from the device; photo to follow. var is healthy.

**Proven (log)**
- `TX_DID_COMPLETE` was logged for the first time, 78 s after SpringBoard began the switch to Setup.
- The 2 s limit was enough: `AC_WAIT timed out` five times, `SEM_STUCK` never.
- The languages later stopped changing. That was not a crash or a hang: both logs run to the end
  and both main threads are idle in their run loops. 265 s after the switch completed, SpringBoard
  logged "screen turning off" and `LOCK_UI enter source=5`.

**Likely, not proven**
- That lock is the idle auto-lock, because without a touch driver there is no user activity.
- The last frame stayed visible because the display shim does not turn the panel off.
- The empty battery icon is not a real reading: there is no battery driver.

**Next:** stop the auto-lock while there is no touch input, then the IST3038C touch driver (M4).

## Run 140: no idle lock, less work competing with Setup

All in SpringBoard, all temporary:
- `-[SBBacklightController _userEventsDidIdle]` does nothing. Both the idle dim and the idle lock
  start there. To be removed once touch works.
- `-[SBApplication autoLaunchIfNecessaryOnBootOrInstall:]` does nothing. It is the likely launcher
  of MobileMail (52 s of CPU in Run 139); a `PROC_WILL_LAUNCH` for it would disprove that.
- `-[BBLocalDataProviderStore loadAllDataProvidersAndPerformMigration:]` does nothing, so the
  Calendar, Reminders, Weather, Photos and Messages notification plug-ins are not loaded.
- Markers: `IDLE_LOCK skipped`, `AUTOLAUNCH skipped`, `BB_PLUGINS skipped`; there should be no
  `LOCK_UI enter source=5`.
- dylib CDHash `a884c943e9723e97fea7f09e6977aca6c814143a`; boot.img sha256 `21a5389a…5e26fc`;
  rootfs sha256 `076b57c0…675aee`. Host tests 13/13.

## Touch: facts read from TWRP (read-only)

- The stock kernel drives the panel as `ist30xxc` at I2C1 `0x70600000`, address `0x50`, input device
  `sec_touchscreen`, interrupt `ist30xx_ts` (counting), supply `vddsim2` at 3.0 V.
- Touch keys: `coreriver-tkey`, address `0x20` on a GPIO-driven I2C bus, interrupt GPIO 90.

Run 140 was flashed to KERNEL and SYSTEM and read back correctly (41 SYSTEM blocks). Not booted yet.

## Touch driver: first part written, NOT in any build

- `tools/xnushim_j3/touch.c`: polled I2C1 transfers and the IST3038C message decoder, following the
  GPL Samsung kernel for this phone. It compiles for the phone but is not in the kernel build.
- `tests/touch_decode_test.c`: host test of the decoder with made-up messages; passes.
- Proven: only the decoder logic. Not tested on hardware: the I2C code and its clock enable.
- Still to do: `vddsim2` power and the scan command, a kernel hook to expose touches, and a helper
  that passes them to backboardd (m0xnu's `touchd.c` is the reference design).

## Run 141 (result below): first contact with the touch chip

Run 140 plus the touch driver's first hardware test. It does not pass touches to iOS yet.

- `tools/xnushim_j3/touch.c`, started 5 s after the display driver from its own thread call:
  1. Power: `vddsim2` to 3.0 V, then on (PMIC `0x40038814` bit 3, `0x4003882c` bits 15:8, step
     10 mV from 1.2 V). Only the touchscreen uses this supply in all six device trees. Each read is
     checked against the register address in the reply; the supply is only switched on after the
     voltage reads back correctly.
  2. Bus: enable the I2C1 clock, 100 kHz, hold the chip, read its ID, release it, start the scan.
  3. Poll every 100 ms. Waits are bounded; three failed attempts turn the driver off.
- Results are in the commpage at user address `0xffff4e00` (kernel pointer at `0x80457114`; the
  kernel uses about the first 0x110 bytes). SpringBoard's probe logs them as `[J3T]` lines.
- `state`: 1 power, 2 bus, 3 polling, ff off. `err` low byte: 1 map, 2 power, 3 map, 4 hold (no
  answer), 5 chip ID, 6 release, 7 start; next byte: number of failures.
- Guess: the I2C1 pins are still set up by the bootloader, and the chip repeats or clears its last
  message when polled without its interrupt line.
- dylib CDHash `c8262adbd81949460ab635d3093d43350ec0c1fa`; boot.img sha256 `bd7fc127…0c66f5`;
  rootfs sha256 `ecc8ba2b…00070f`; 41 SYSTEM blocks changed. Host tests 13/13, decoder test OK.

### Run 141 rebuilt with a CPU speed reading

- Run 140 was stopped early and gave no result; Run 141 contains all its changes, so this run tests
  both.
- Added: the touch driver measures the CPU clock (cycle counter against the 32.768 kHz timer, about
  10 ms, at start and every 600 polls) and reports it in kHz as the last value of the `[J3T] state`
  line. It changes no clock settings. Nothing in this port sets the CPU speed, so it is whatever the
  bootloader left, and it had never been measured.
- These replace the hashes above: dylib CDHash `923c5e44a6a03c4a324f348a5629235b1f671daf`; boot.img
  sha256 `2bdfd851…8f09b4`; rootfs sha256 `047d1622…53fdca`. Host tests 13/13, decoder test OK.

## iOS touch helper written (NOT in any build yet)

- `tools/iosbin/j3touchd.c`, started by launchd from `com.j3.touchd.plist`: reads the fingers from
  the commpage and sends digitizer events to backboardd. The event layout, virtual HID device and
  sender lookup are adapted from m0xnu's `touchd.c` (GPL-3.0).
- Proven on the Mac only: finger tracking (`tests/touchd_slots_test.c`), and that every imported
  function name exists in this iOS version's shared cache.
- Guess: launchd accepts a new service file. The rootfs has no `xpcd_cache.dylib`, and renaming
  service files already works, so it appears to read the folder.
- To do before use: poll faster than 10 times a second while touched without wasting CPU (400 kHz
  bus, or check GPIO 142 before reading), and add the helper to the rootfs and trust cache.

## Order of work agreed on 2026-12-22

1. Touch. 2. CPU speed, if the Run 141 reading is low. 3. Second CPU core for iOS. 4. GPU.
5. Cores 3 and 4 as helpers outside iOS.

### Prepared while Run 141 was running (not in a build)

- Touch polling: every 12 ms while touched and shortly after, otherwise every 30 ms (Run 141: always
  100 ms).

## Multicore: what the iOS kernel and the chip allow (read from code, nothing tried)

- The n94 kernel's per-CPU table (`CpuDataEntries`, `0x803fe000`, 16 bytes per CPU) has room for
  **4** CPUs, not 2: `cpu_broadcast_xcall` (`0x800bd5dc`) loops over 4 entries and the lookup at
  `0x800c7888` checks 4. Other limits may still exist.
- `processor_start` (`0x80029754`) and `ml_processor_register` (`0x800c78c4`) are intact; this port
  disables extra cores with `cpus=1` and an empty `exy_cpu_start`.
- Samsung's `platsmp.c` gives the power-on steps for cores 1 to 3: write the entry address and a
  release bit, hold the core in reset, power it up, release the reset.
- Missing: a timer for each core (all timing now uses the single GPTIMER0), interrupts between
  cores, start-up code that turns on the MMU and caches coherently, and device tree entries.

### Physical buttons (written, NOT in a flashed build)

- `tools/xnushim_j3/buttons.c`: home and volume up from the SCI keypad (`0x40250000`), power and
  volume down from PMIC EIC inputs 2 and 10, polled every 40 ms and shared at commpage + `0xfc0`.
- `j3touchd` sends home and volume to iOS. Power is only logged: iOS would switch the screen off,
  and this port cannot wake it yet.
- Proven on the Mac only: decoding (`tests/buttons_test.c`), and that the full kernel links with it.

## GPU: how close m0xnu's driver is (read from code, nothing tried)

- Same family: Mali-400 here (`0x60000000`, 2 pixel processors) and in m0xnu (4 pixel processors),
  on the same iOS kernel. m0xnu supplies a kernel driver, a Mesa Lima build and an iOS GL driver.
- Needs replacing for this phone: GPU power, clock and voltage control, all physical addresses,
  the memory pools (m0xnu's are at `0x62000000` to `0x7e000000`), the outer cache handling (PL310)
  and the display hand-over.
- Needs checking: whether its code can be told to use 2 pixel processors throughout.

### GPU contact test (written, NOT flashed, off by default)

- `tools/xnushim_j3/gpu.c`: powers the Mali-400 (PMU `0x402b0020` bit 25, reset `0x402b00b0` bit 4,
  clock gate `0x402e0000` bit 27), sets its slowest clock (153.6 MHz) and reads the versions of the
  geometry processor and both pixel processors. It draws nothing. Results: commpage + `0xf80`.
- Built only with `J3_GPU_TEST=1 make xnu`. If the block is not really powered, the first access can
  freeze the phone, so it gets its own run.
- m0xnu's `mali400.c` keeps chip code apart from phone code. Its loops assume 4 pixel processors
  (`mali_init`, `mali_pp_clear`, `mali_run_job`) and need changing to 2.
- Next: page tables and L2, a solid colour clear, one recorded triangle, then the Mesa driver.
- **Solid colour test (written, NOT flashed):** `J3_GPU_TEST=2` runs the contact test, then resets each pixel
  processor, gives it page tables and lets it fill one 128x128 picture; the CPU checks every pixel. Nothing
  reaches the screen. Work memory is the unused 464 KiB below the framebuffer (`0x9eb00000`).
  Results: `[J3G]` lines, step 11 and err 0 = passed (error codes in `gpu.c`).
- It starts 3 minutes after the display and shows each step on the bottom text line before trying it, so a
  freeze names the step. The result stays for a minute: `GPU step OK|ER err raw pixel`.
- Proven on the Mac only (`tests/gpu_job_test.c`): the page tables let the chip write only to those two
  pictures. The job registers and tile list are identical to those of m0xnu's `mali400.c`. The kernel links.
- m0xnu also has the iOS side: an OpenGL ES 1.1/2.0 driver bundle (`gpu/ios-gl`) on a patched Mesa.
- Proven on the Mac only: the ID check, and that the kernel links with the test on and off.

### Run 141: first observations (logs not pulled yet)

- Hello was on the display about 13 minutes after the reboot (photo), so the
  touch contact test and Run 140's changes did not stop the boot.
- Still open: touch, CPU speed and idle lock results, which need the logs. Faint thin lines on the
  screen are either scratches or drawing leftovers.

## Run 141 result: the touch chip works from our kernel

Hello about 13 minutes after the reboot. Log from the `/var` pull after the run.

Proven:
- The chip answered at the first attempt: ID `0x038c` (IST3038C), `state=3`, `err=0`, 7,827 polls,
  **0 failed reads**, 353 reports (252 distinct ones logged).
- Positions are right and not flipped. Corner taps in order: top left (84, 86), top right (495, 126),
  bottom left (30, 1186), bottom right (544, 1177), middle (259, 651). An earlier round gave
  (96, 119), (632, 135), (68, 1194) and (339, 650). Two fingers at once were also reported.
- A release is reported once as `0x0c000c00` (no fingers), and the chip repeats its last message
  while nothing changes. The I2C1 pins are set up by the bootloader.
- `vddsim2` was off at 1.8 V before the driver and on at 3.0 V after it.
- CPU: **1,496 to 1,501 MHz** in every reading. Raising the CPU clock is therefore not an easy gain,
  so that step is dropped and a second core comes next after touch.
- Idle lock: `IDLE_LOCK skipped` was logged and the languages kept changing to the end of the run.
- `AUTOLAUNCH skipped` and `BB_PLUGINS skipped` were logged.

Disproved: `autoLaunchIfNecessaryOnBootOrInstall:` is not what starts MobileMail. It was still
launched with that method disabled.

The phone's unique partitions (efs, prodnv, modem settings and the other small ones) are now backed
up outside the repository, each checked by SHA-256.

## Run 142 (result below): touches and buttons passed to iOS

- Kernel: `touch.c` polls every 12 ms while touched and 30 ms otherwise; `buttons.c` is included.
- Rootfs: `/usr/libexec/j3touchd` and `/System/Library/LaunchDaemons/com.j3.touchd.plist`. The plist
  reuses the disabled `com.apple.DumpBasebandCrash.plist` file so that it stays owned by root.
- Power is only logged. The idle lock stays disabled.
- Look for: `J3Touch.log` with `start device=1`, `connected`, `finger 1 down`; "slide to set up"
  following the finger.
- Guesses: launchd starts the new service, and backboardd accepts its events.
- j3touchd CDHash `f5c0d5f317e9413841a75901d5b8cfbead327e20`; boot.img sha256 `5ac90b9f…2cfd`; rootfs
  sha256 `dcb6a7a7…0f68`; 58 SYSTEM blocks changed. Host tests 13/13 and four C tests OK.

## Second CPU core: first version (works since Run 152, after fixes)

m0xnu runs this same iOS kernel on four cores (its README lists `cpus=4` as working), so the kernel
side follows its method. The SC9830 parts come from Samsung's `platsmp.c` and `timer_sc8830.c`.

- `smp.c`: gives core 1 its CPU data, sets the boot ROM jump address (`0x20e00018 + 4`), releases it
  from the holding pen, powers it on (PMU `0x402b0008`) and waits up to 100 ms for it to report in.
  If it does not, the kernel is told that the start failed.
- `fiq.S`: core 1's entry (own interrupt registers, then the kernel's `start_cpu` at `0x800c7010`).
- Core 1's timer is APTIMER0 (`0x40220000`), interrupt ID 61. Core 0 keeps GPTIMER0, ID 60.
- The PMIC bus is now locked across cores. It was only protected against interrupts on the same
  core, which was enough for one core. eMMC transfers already use a kernel mutex.
- Off by default. `cpus=2` in the boot arguments turns it on; the two images differ in 2 bytes.

Checked: both images build, core 1's entry code disassembles as written, host tests pass. The iPhone
device tree already describes `cpu1`.

Guesses: core 1 leaves the boot ROM in the same (secure) state as core 0; the rest of the shim
(display, touch, logging) copes with two cores.

### Two-core test: reporting and console lock (used from Run 145)

- The console shared one cursor between cores without a lock. It now takes one after core 1 is
  asked to start. The wait is bounded, so a panic can still print.
- `[J3C] ncpus,step,rst,pd,pwr,fiq0,fiq1` in SpringBoard.log shows how far core 1 got: 1 asked to
  start, 2 data ready, 3 powered but silent, 4 running our entry code. `fiq1` rising afterwards means
  that iOS itself is running on it.
- `[J3P] LAUNCH_BT` records the call stack for each app launch, to find what starts MobileMail. The
  Run 141 log only shows that it starts soon after the SpringBoard watchdog lines.
- New probe CDHash `510feb69992af71bb1df1c0bc87062e4c4c7a6ba`: not yet in the trust cache or a rootfs.

## Run 142 result: iOS never started the touch helper

Hello was reached. "Slide to set up" did not move, and Home and volume up did nothing.

Proven:
- The kernel side still works with the faster polling: chip `state=3`, no failed reads, 2,131 reports.
  Swipes are recorded properly, for example (69, 1188) to (696, 1170) across the slider in 0.4 s.
- `j3touchd` left nothing in `/var`, not even the log file that launchd should create for it.
- `com.j3.touchd` was missing from `com.apple.jetsamproperties.N94.plist`. launchd refuses a label
  without `ExecuteAllowed` there. This was already written down in `M3D-MINIMAL-LAUNCHD.md` after
  Run 80 and was missed when Run 142 was built.
- The idle lock fix worked again.

Still a guess: that this was the only thing in the way. launchd's refusal itself was not logged.

## Run 143 (result below): helper allowed to run

- SYSTEM only: `com.j3.touchd` added to the jetsam properties with `tools/iosbin/allow_daemon.py`. The
  other entries are unchanged. 50 blocks differ from Run 142; rootfs sha256 `1de3386f...125a`.
- The kernel stays at Run 142 (`5ac90b9f...2cfd`). The second-core and launch-trace code is not in it.
- Look for `J3Touch.log`: `start device=1`, `connected`, `finger 1 down`.

## Run 143 result: iOS receives touches; slides arrive cut short

The slider moved right slightly and sprang back on several attempts (seen by the tester; the 3 s video
does not show it). The Hello screen was not passed. Home and volume had no visible effect.

Proven:
- launchd started `j3touchd`. Log: `start device=1`, `connected after 64 polls`, sender
  `0x100000197`, then finger and button lines. The missing jetsam entry was what blocked Run 142.
- backboardd received the events: 21 touches, in `backboardd.log` with times and positions.
- Slides were cut short before they reached iOS. First attempt: the kernel's last reports are at
  x = 699; backboardd got x = 31, and the release 8 s later still at x = 31. Other slides arrived as
  3 to 7 points and ended between x = 226 and 554.
- Cause: `j3touchd` only read the current state, and did not get the CPU for up to 8 s while iOS
  was drawing. On release it reported the last position it had seen.

Not understood: backboardd warns `event with no senderID -- sender:(null)` for each event. The events
do carry one, and the slider reacted, so it is treated as harmless for now.

## Run 144: slide to unlock works, Setup reached "Connect to iTunes"

- `j3touchd` replays the reports it missed from the kernel's ring of 16, so a release happens where
  the finger really lifted, with the time at which it happened. It also asks for real-time scheduling.
- The host test covers a complete slide between two reads.
- One core. The kernel contains the second-core code, switched off, plus the locks written for it and
  the app launch trace.
- boot.img sha256 `9ce8d035...b8e2`, rootfs sha256 `e8af5518...48d8`, 62 SYSTEM blocks changed from
  Run 143. Helper CDHash `f5a7aa140d2e6235833737c19f70606e5fc990f2`; all 17 hashes in the kernel once.
- **Result (seen by the user):** the first slide opened Setup, and the user got as
  far as "Connect to iTunes". Hello appeared roughly 13 minutes after the reboot, as before.
- Proven: a complete slide is enough for Setup to move on, and taps work on the screens after it.
- From the logs (var147): the slide was reported whole, x = 97 to 589 in 1.9 s, and the three taps
  after it (each held 0.3 to 0.5 s) arrived complete; the helper logged no missed reports. The helper got real-time
  scheduling (`realtime=0` is success). Slide to last tap: about 62 s.
- SpringBoard "finished startup after 531 s" (508 s in Run 143), of which about 223 s was its own CPU
  time by the end of the run. TRANSITION_BOOT took 181 s (152 s in Run 143).
- MobileMail was not launched in this run, so the trace could not show what starts it.
- Setup logs "Couldn't find a WiFi device", as expected without a driver.
- Not known: buttons. The helper logged no button events in this run (it did see volume up in an
  earlier one). What the 300 s of start-up outside SpringBoard's CPU time goes to is still a guess.

The earlier two-core build was not flashed. It becomes the run after this one: build with
`J3_CPUS=2 make xnu ...` and look for `[J3C]` step 4 with `fiq1` rising.

## Where the 13 minutes go: storage and memory (used from Runs 146 and 147)

Found while reviewing the boot, during Run 144:

- eMMC runs on 1 of 8 data lines at 24 MHz: at most 3 MB/s, and the CPU waits in a loop meanwhile.
- iOS gets 120 MiB of the phone's 1.5 GiB, because the modem's shared memory starts at `0x87800000`.
  The iPhone 4S has 512 MiB. A guess: iOS keeps dropping code pages and reading them again.
- SpringBoard's own start-up took 508 s in Run 143 (backboardd log).

How much of the boot each one costs has not been measured. Written, not in a flashed build:

- `emmc.c`: 8 data lines at the same clock (theoretical limit 24 MB/s). The GPT header is read 16 times
  on the wide bus and compared with the 1-line copy before the wide bus is used. A failed transfer
  is retried, and drops back to 1 line if it keeps failing. Before, a failed transfer was not retried.
- `J3_MEM=big make xnu ...`: memory up to `0x9eb00000`. `exy_page_skip` in pmap_startup's loop steps
  over shared memory, the modem area and the panic log, which leaves about 418 MiB. Default: 120 MiB.
- The display code rejected surfaces above 120 MiB; it now accepts the larger range.
- New lines in SpringBoard.log: `[J3I]` (KiB read and written, ms spent in transfers, data lines and
  retries) and `[J3M]` (free, active, inactive, wired pages, page-ins, page-outs).
- Probe CDHash `afcaec05a7fcb4f286732849a564f9b7053319e1`: not yet in the trust cache or a rootfs.

Guesses: nothing else uses the added memory; the modem's processor stays out of it.

## Run 145: second core, 8-line storage, counters: froze while launchd was starting services

- `J3_CPUS=2`, 120 MiB as before (the larger memory gets its own run, because it has no fallback).
- Contains the 8-line eMMC mode and the `[J3I]` / `[J3M]` counters described above. Probe CDHash
  `afcaec05...19e1` is now in the trust cache; all 17 hashes are in the kernel once.
- Fixed before flashing: after a failed transfer the retry could be rejected because of the card's
  report about an unneeded CMD12. CMD13 now reads that report first.
- boot.img sha256 `674338ac...0814`, rootfs sha256 `145d5829...b7c5`, 205 SYSTEM blocks changed.
- To compare with Run 144: time to Hello, `[J3C]` step 4 with a rising `fiq1`, `[J3I]` lines = 8.
- **Result (photo):** the console stopped while launchd was starting its services. The last lines are
  a launchd assertion message (seen twice) and four `watch armed` lines, about 49 s on the phone's
  counter. No Apple logo or Hello.
- The status line shows core 0 at `0x800c835c`, i.e. just after `cpsie if` in machine_idle
  (`0x800c8354`): core 0 had nothing to run. The status line does not show core 1.
- The log files did not grow, so our probe had not started. The log pull is incomplete (172 MB of
  1 GiB): the phone dropped off USB while `/dev/mem` was being read for leftover memory, and that read
  probably crashed it. **Do not read `/dev/mem` on this phone.**
- Not proven: which change caused the freeze. An idle core 0 suggests that work given to core 1 never
  finished. Storage had read launchd and its services by then, but it is not cleared either.
- Suspect: `cpu_idle` clears ACTLR.SMP (`bic r5, r5, #0x40` at `0x800bd404`) on each idle pass. The
  kernel and the four-core m0xnu port run on Cortex-A9; this phone has Cortex-A7 cores.
- For the next two-core build: keep ACTLR.SMP set in idle, and show core 1's PC, step and timer count on
  the status line.

## Run 146: one core, 8-line storage: Hello in 8 minutes instead of 13

- The Run 145 kernel with `J3_CPUS=1`; SYSTEM is unchanged. Separates the two changes and measures
  what the storage mode does to the boot time (`[J3I]`, `[J3M]`).
- boot.img sha256 `bd35323f...f4b3`.
- **Result:** Hello after 8 minutes (user's timing; about 13 before). Slide, taps and Setup up to
  "Connect to iTunes" work. SpringBoard start-up 403 s (531 s in Run 144).
- Storage at the end of the run: 1,129 MiB read, 42 MiB written, 101 s spent in transfers (11.4 MB/s),
  8 lines, no retries. At the old limit of 3 MB/s the same reads would take over 6 minutes.
- Memory: 281,695 page-ins (1,100 MiB) account for almost all reads. At the end 6 MiB was free and
  42 MiB wired, out of 120 MiB. Still a guess: how much of that was the same data read again.
- Home, volume down and power reached the helper; volume up did in an earlier run. The user saw a
  reaction only to home. iOS's handling of the others has not been checked.
- Hello looked wrong for a moment, and the status bar appeared first. Cause not known.
- The storage mode is therefore not what froze Run 145.

## Run 147: one core, 418 MiB of memory: Hello in 6:30 to 7 minutes

- `J3_CPUS=1 J3_MEM=big`; SYSTEM is unchanged. boot.img sha256 `f7696ba8...a077`.
- Checked in the kernel: nothing clears the mappings above the memory size when phys == virt, and the
  kernel's own address range starts at `0xc0000000` for any memory size.
- No fallback: if iOS cannot use the added memory it will probably stop early in the boot.
- **Result:** Hello after 6:30 to 7 minutes (user's timing; 8 in Run 146). Slide, taps and Setup up to
  "Connect to iTunes" work; no glitch at Hello this time. SpringBoard start-up 356 s (403 s).
- Memory: about 200 MiB still free at the end, no page-outs. Storage: 256 MiB read (1,129 MiB in Run 146),
  24 s in transfers, no retries. So most of the earlier reads were the same data read again.
- CPU time at the end: SpringBoard 30 s (223 s in Run 144), backboardd 26 s, Setup 3 s.
- **What the boot waits for:** 42 of the 45 SpringBoard main thread samples up to 420 s are inside
  `+[AVSystemController sharedAVSystemController]` (Celestial). mediaserverd is disabled, so creating
  the controller fails. The function tries 25 times with a 0.25 s sleep each, returns nil and does not
  remember it; SpringBoard's media and volume code calls it again and again.

## Run 148: one core, no repeated waits for the audio service: Hello in under 2 minutes

- `libj3probe` replaces `sharedAVSystemController`: one attempt, then the same nil at once; it looks again
  after a minute. When an attempt succeeds the original function runs. Used in SpringBoard and Setup.
- `J3_CPUS=1 J3_MEM=big`. boot.img sha256 `502b505f...521c`, rootfs sha256 `451f1c46...fa89`, 51 SYSTEM
  blocks changed. Probe CDHash `e4a52684e85690959292762197f27586270fcfbd`; all 17 hashes in the kernel once.
- **Result (user's timing, logs not read yet):** Hello in under 2 minutes, from about 13 in Run 144. The
  status bar appears first and Hello follows quickly.
- Proven: the audio service wait was most of the remaining boot time.
- From the logs (var151): one failed attempt at 72 s, 34 further calls answered at once, one new attempt
  after 77 s. TRANSITION_BOOT finished at 81 s (274 s in Run 147). About 180 MiB free, no page-outs, 259 MiB
  read, no storage retries. Volume up, volume down and home reached the helper.
- At 287 s SpringBoard restarted with "Relaunching SpringBoard for reason SetupLanguageChange": the region
  had been changed in Setup (en-AF to en-AL). That is what iOS does, not a crash. The logs end about
  18 s later, with SpringBoard and Setup starting again, so the end of that restart was not recorded.
- The second core moves to a later run: with 60 s of CPU time in a 7 minute boot it could not help much.

## Run 149: the home screen works, and Settings opens

- `libj3probe` answers SpringBoard's two questions (`J3_SKIP_SETUP`): `-[SBSetupManager updateInSetupMode]`
  returns NO and clears setup mode; `-[SBLockdownManager lockdownState]` returns 3 (what SpringBoard stores
  for "Activated") and `brickedDevice` returns NO. Nothing on disk changes, mobileactivationd stays
  disabled, and other processes still see no activation state.
- Same kernel options as Run 148. boot.img sha256 `b485d9f2...2f5c`, rootfs sha256 `37903f7e...4555`, 32 SYSTEM
  blocks changed. Probe CDHash `5204927aafb0b166ce9987941cd47c59eb873ac4`; all 17 hashes once.
- Expected: the boot goes through `lockUIFromSource:7`, which Setup boots skip, so the lock screen comes
  first. Neither it nor the home screen has been shown on this phone before.
- **Result (seen by the user):** the home screen appeared in about the same time as
  Hello did in Run 148. It works but is quite slow; Settings opened and could be used.
- **From the logs (var152):** Setup was skipped at 73 s and Settings started at 124 s. No other app was
  started. SpringBoard used 5-12 s of every 10 s sample for the whole run, also when nobody touched
  the phone; backboardd, which draws the screen, used 0-4 s.
- **Cause found in the code and seen in the samples:** `-[NCWidgetDataSourceManager
  _beginContinuousPlugInDiscovery]` asks `pkd` for Notification Centre widgets. `pkd` is disabled here, the
  request fails, and the completion block starts the next one on the main queue with no delay. How much
  of the slowness this explains is still a guess until a run without it.
- **Buttons:** none had a visible effect. Power is only logged by `j3touchd`, on purpose, because the port
  cannot wake the screen yet. Volume goes through the audio service, which is disabled. Home was pressed
  four times while Settings was open: backboardd got every press, but Settings did not close. backboardd
  prints "event with no senderID" for them; its code then treats the source as built-in, so that alone
  should not block them. Where they are lost is not known.

## Run 150: no widget search loop, home button and more apps work

- `rep_nc_discover` skips the widget search, so Notification Centre has no widgets.
- Home: each step in SpringBoard is logged (`HID_EVENT`, `HOME down/up/action/double press/held`). If a press
  has not led to an action after 0.8 s (2.5 s if the release did arrive), `home_main` calls
  `_handleMenuButtonEvent` itself. This is a fallback, not a fix for the lost event.
- Same kernel options as Run 149. boot.img sha256 `bbf59b1f...187c`, rootfs sha256 `fbe32c6c...84a3`, 53 SYSTEM
  blocks changed. Probe CDHash `0c56f2cc71066454023a8012a447b8b283f307c8`; all 17 hashes once.
- **Result (seen by the user):** home works. Settings, Calculator, Clock and Health open. Clock fills the
  screen; Calculator and Health have black bars. Notes stays black. The app switcher opened after a
  while. Swiping between pages feels no faster than before.
- **CPU, from the logs (var153):** SpringBoard used 48 s in 34 samples, against 191 s in 26 samples in Run
  149. In most later samples all processes together used 0-5 s of 10, and SpringBoard's main thread was
  idle. So the widget loop was real, but it was not what limits swiping. backboardd (drawing) is now the
  largest user; that drawing without the GPU sets the swipe speed fits this, but was not measured.
- **Home:** both press and release reach SpringBoard and are handled, so the Run 149 idea that they are lost
  on the way was wrong. The release does not lead to the action; nearly every time our fallback did it,
  2-3 s later. Why iOS does not act is not known. No double press is in the log, which ends before the
  run did, so how the app switcher was opened is not confirmed.
- **Notes:** the process starts, uses no CPU time and never reports that it has launched. Cause unknown.
- **Black bars:** Calculator and Health list only Apple's screen sizes in `UILaunchImages`; Clock has a launch
  storyboard. This screen is 360x640 points, which no iPhone had. Likely the cause, not tested.

## Run 151: second core with the idle fix: froze on the Apple logo

- Same rootfs as Run 150; only the kernel changes (`J3_CPUS=2 J3_MEM=big`). boot.img sha256
  `5ed25df7...fc92`. ACTLR.SMP patch checked in the image; all 17 hashes once.
- Read again before this run: the n94 idle code clears ACTLR.SMP, spins (it has no WFI), then cleans and
  invalidates its L1 cache and only then sets the bit again. Interrupts are on meanwhile. If the other core
  sets a signal bit in that window, the write-back can overwrite it, and the wake-up is lost. This fits
  the Run 145 freeze but is not proven to be its cause.
- Samsung's `platsmp.c` and `cpuidle-scx35.c` also leave the core's auto-shutdown bit set while idling, and
  without a WFI nothing should trigger it, so it stays as it is.
- Storage: transfers are serialized by a mutex. The writes from the debug FIQ, which skip it, are disabled;
  only a panic still uses that path.
- **Result:** text looked normal, then the Apple logo stayed still until the phone was restarted about 8
  minutes in. No SpringBoard, ps or `[J3C]` lines were written.
- **From var154:** iOS mounted `/var` and started its services. The last change on storage is about 45 s
  after boot (lockdownd and containermanagerd files). iOS normally writes its changes out regularly, so
  it stopped at about that time or soon after. TWRP's `last_kmsg` only holds the bootloader's log.
- So the ACTLR.SMP patch did not cure the freeze. It stays in, because the reasoning for it still holds.

Checked and found right for two cores: page tables and normal memory are shareable (PRRR/NMRR, TTBR and
section bits), TLB flushes are the inner-shareable kind, and the maximum core count comes from the emulated
interrupt controller, which reports two. So iOS programs should not pick their one-core code paths.

**Suspect: core 1's own timer.**
- Our code opened APTIMER0's bus clock but not its 32 kHz clock (`REG_AON_APB_APB_RTC_EB` bit 5). Test code in
  Samsung's `pm-scx35.c` opens both. How the bootloader leaves the bit is not known yet.
- Samsung's timer driver waits for the timer's busy bit before each new load. Ours did not.
- No run has ever shown that this timer fires.
- Run 151 sent core 1 a sample FIQ every 250 ms, which also makes it check its timers. That stopped when the
  UI took over the screen, which is where the run froze. Run 145 did not have it and froze earlier.
- All of this fits a timer that is dead or loses loads. None of it proves it.

## Run 152: two cores reach the home screen

- KERNEL only, `J3_CPUS=2 J3_MEM=big`, rootfs unchanged from Run 150. boot.img sha256 `00adb6a5...5e44`. All 17
  hashes once.
- Opens the 32 kHz clock, waits (bounded) for the busy bit on core 1's timer, and keeps the 250 ms sample FIQ
  going after the UI starts, as a safety net.
- Status line: core 0 PC, core 1 PC, core 1 mode bits, step, all FIQs on core 1, timer interrupts on core 1.
  With two cores it is also drawn over the UI when the picture has not changed for 20 s.
- `[J3C]` with this kernel: `rst` = core 1 timer interrupts, `pd` = 32 kHz clock gates before our change
  (bit 5 clear = the timer had no clock).
- The debug sampler's 1 ms window at 108-125 s is off with two cores.
- **Result: iOS runs on both cores.** About ten minutes of use, including opening and closing apps quickly,
  without a freeze. Settings, Calculator, Clock, Calendar, Reminders, Stocks, Health and Weather opened. The
  on-screen keyboard and Spotlight search work, slowly. Notes stays black. Apps open slightly faster;
  swiping is not smoother (tester). Calendar shows 2016, because the port starts from a fixed date.
- **Speed (var155):** `TRANSITION_BOOT` at 60 s, against 77 s in Run 150. App launches logged 0-1 s from start
  to launched, against 0-2 s. libdispatch uses its multi-core code. One run each, so these are rough.
- **Core 1's timer works:** 15,282 of its own interrupts out of 17,589 FIQs at the last sample.
- **The clock theory was wrong.** The 32 kHz gates read `0x000383ff` before our change, so bit 5 was already
  set. What is left is the wait for the busy bit and the sample FIQ that now continues after the UI starts.
  Which of the two stopped the freeze is not known; both stay.
- **Home button:** iOS received the presses (`HOME down`/`HOME up`), but several got no action, for example at
  130, 176, 181, 427 and 439 s. iOS never acted by itself; only our fallback did. The fallback finds
  presses by polling every 50 ms, so it can miss short ones. It should use the delivered event.
- **Notes:** starts, then uses almost no CPU time and never reports a launch, as with one core.
- For the last seconds the tester ran the phone on USB power without a battery. It kept running, slower.
  Cause not known. Not safe for the storage, so not to be repeated on purpose.
- Open: no lock screen appears at startup.

## Run 153: every home press works; charger readable, gauge switched off

- KERNEL and SYSTEM. `J3_BATTERY=1 J3_CPUS=2 J3_MEM=big`. boot.img sha256 `25220522...924f`, rootfs sha256
  `f0a6f588...ab88`, 36 SYSTEM blocks changed, probe CDHash `b8ab04bfb9cfadf303a9a965e71e1a3a20b546ef`; all 17
  hashes once.
- Home: 0.4 s after a release, one press runs `_handleMenuButtonEvent` and two run `handleMenuDoubleTap`, unless
  iOS has answered by itself. The polling thread is gone. Also logs whether iOS thinks the screen is dim,
  one possible reason for ignoring a press.
- To check: every press gets a `HOME action` or `HOME double press`; `[J3B]` err 0 with a sensible voltage and
  level; what the charger settings are while iOS runs.

- **Result (var156):** single home presses work (tester); all 14 recorded presses got an action. iOS never thought
  the screen was dim, so that is not why it ignores presses. Settings, Clock, Maps and Safari launched.
- **App switcher did not open:** all 14 presses came through as single ones, at least 2 s apart, although the
  tester pressed twice quickly. Cause found in the code: the kernel and the helper passed on only whether the
  button is held now, so a release and press between two looks left no trace.
- **Charger works:** registers read without errors. Settings while iOS runs equal those in TWRP (4337.5 mV, 975 mA).
  Status changed several times (`0x904`, `0x008`, `0x824`, `0x804`) while the tester unplugged and plugged USB; not
  decoded yet.
- **Gauge gave nothing (err 2):** it is switched off after a restart; Samsung's driver switches it on.
- **Why there is no lock screen:** `SBLanguageRestartForSetup` is still true in the saved SpringBoard settings
  (checked in var156). Setup set it for the language change in Run 148, and only a finished Setup clears it. While
  it is set, `_transitionToBootDestination:` does not lock. The logs agree: no lock request in Runs 150 and 152.

## Run 154: lock screen, app switcher and battery gauge work

- KERNEL and SYSTEM, options as Run 153. boot.img sha256 `657ded68...1a5f`, rootfs sha256 `c79879dd...170d`, 98 SYSTEM
  blocks changed. Probe CDHash `62b55654df78b1213f55b1b20ff6ddf1f7149dc8`, j3touchd
  `58f7573dded98dd72789298363f913cf491c32b2`; all 17 hashes once.
- Lock screen: the probe clears the leftover setting before iOS reads it and logs the result (`LOCK leftover`).
  Risk: in Run 134 the lock screen kept the main thread busy for minutes. The port is much faster now, but
  this has not been tried since.
- Buttons: the kernel keeps the last eight states, looks every 20 ms, and the helper replays all of them.
  Double press window 0.5 s.
- Gauge: sets PMIC `0x800` bit 8 and `0x808` bits 6-7, as Samsung's `sprdfgu_hw_init`. Nothing is written to the
  charger.

- **Result (tester):** the lock screen appears at startup, looks right, and slide to unlock worked first time. The
  app switcher opens on a double press. No freeze. The recorded part of the run is about 5 minutes.
- **From the logs (var157):** the leftover setting was 1, then 0 after our change, and it is gone from the saved
  settings. iOS then asked for the lock screen itself (source 7); that took about 3 s. `TRANSITION_BOOT` at 58 s,
  against 59 s in Run 153, so start-up is not noticeably slower.
- **iOS now handles home presses itself:** single, double and held presses all came from iOS and our fallback
  never ran. So the missing lock and unlock at startup probably also caused the ignored presses since Run 149;
  that link is not proven.
- **Gauge works:** err 0 in all 8 samples. On USB 4314-4316 mV, +29 to +89 mA; unplugged 4185 falling to 4103 mV,
  -306 to -449 mA. The level Android saved is 100.
- **Our percentage is rough:** 96 to 90 within two minutes unplugged, then 100 again on USB. It is worked out from
  voltage alone, so it needs smoothing or charge counting before it is shown.
- **Charger status decoded** (registers 06-08): `0x0904` USB present, charging, nearly full; `0x0804` USB present,
  charging; `0x0008` no USB. This matches the tester's unplugging. Charger settings unchanged.
- TWRP is reached by taking the battery out; the button combination does not work from iOS.

## Run 155 (KERNEL + SYSTEM): battery level in iOS and first GPU test work; restart went to download mode

- KERNEL and SYSTEM. `J3_GPU_TEST=2 J3_BATTERY=1 J3_CPUS=2 J3_MEM=big`. boot.img sha256 `59b02e40...feb8`, rootfs
  sha256 `14187cd6...e56e`, 47 SYSTEM blocks changed. Probe CDHash `c8f541cc842167f6b0577161440c51c172424b91`,
  j3touchd `54d6a36d346d3bc07704155076cc9bad0e42972b`; all 17 hashes once.
- **Battery level:** starts from the voltage, then counts charge in and out (2600 mAh), with a slow pull towards the
  voltage. Reported through iOS's own `IOPMPowerSource`, with addresses and call order from m0xnu. Never 0 and
  never "critical", so a wrong reading cannot make iOS shut down. Charging itself is not touched.
- **Restart to TWRP:** volume down + home for about 3.5 s. j3touchd syncs and calls `reboot(0)`; the kernel leaves
  Samsung's "recovery" value (`0x12345674` at internal memory `0xf90`) and lets the chip watchdog reset the phone.
  The phone's own bootloader compares that value with the same pattern. If iOS hangs, the kernel restarts
  anyway 28 s after the hold began.
- **GPU test:** see "GPU contact test". Runs 3 minutes after the display starts.

Result (user, photo of the GPU line, var158):

- **Proven, GPU:** step `0x0b`, error 0, pixel `0xffc45566` as expected, on the screen and in the log. The chip
  powers up, both pixel processors finish a colour fill, and iOS keeps running. Not covered: geometry, shaders,
  textures, interrupts, and iOS using the chip.
- **Proven, battery:** the icon shows the level and follows USB being unplugged and connected. Unplugged, about
  -340 mA: the voltage-only figure dropped from 100 to 92 % at once, the level given to iOS went 100 to 98 %.
  Accuracy over a full discharge is not tested.
- **Restart hold:** j3touchd logged the request, the screen went black late (user: nearer 30 s than 5 to 10) and
  the phone came up in download mode. `/var` was not marked as cleanly unmounted.
- **Guess:** `reboot(0)` hung or was refused (the log cannot tell which) and the 28 s fallback did the reset; the
  bootloader then read the still-held volume down + home as its download mode shortcut. Its strings list
  "download mode (vol dn + home)" and "recovery mode (vol up + home)". Whether the recovery value in memory works
  on its own is unknown.
- **Changed for Run 156 (untested):** the hold is volume up + home; j3touchd only writes the files out, and the
  kernel restarts the phone 10 s after the hold began.

## Run 156 (KERNEL + SYSTEM): the GPU draws its first triangle

- KERNEL and SYSTEM. `J3_GPU_TEST=3 J3_BATTERY=1 J3_CPUS=2 J3_MEM=big`. boot.img sha256 `90c912a6...7adc`, rootfs
  sha256 `ba56980b...d3d5`. j3touchd `d063ea8c0900c7fbdb923e42c758563f3d0a6f5c`, probe unchanged.
- **Triangle (`tools/xnushim_j3/gpu_tri.h`):** after the colour fill, the geometry processor runs a vertex shader
  and sorts one triangle into tiles; both pixel processors then draw half the tiles each, blending red, green
  and blue corners. The CPU checks each pixel (up to 4 of 255 off; pixels on the edges are skipped) and copies
  the picture to the screen above the result line for a minute. Passed = step `0x0e`, error 0.
- Shaders and commands come from m0xnu's recorded triangle (`gpu/mali400/tri.dump`).
- Proven on the Mac only: compared with that recording, only addresses and picture size differ; the chip's page
  tables let it write only to its own pictures and lists.
- **Restart to TWRP:** volume up + home for 10 s.

Result (var159; the user did not see the picture on the screen):

- **Proven, GPU:** step `0x0e`, error 0. The geometry processor ran the vertex shader and sorted the triangle,
  both pixel processors drew their half of the tiles, and every checked pixel was right (within 4 of 255). The
  middle pixel read `0xff565355`; an equal mix of the three corners is `0x555555`. iOS kept running.
- Not covered: textures, blending, depth, interrupts, larger pictures, and iOS using the chip.
- **Not seen:** the picture and result line on the screen. They stay for only a minute, so they were probably
  missed; that they appeared is not proven. To do: keep the result up longer.
- **Proven, restart hold:** volume up + home restarts straight into TWRP (user). Whether the note for the bootloader
  or the still-held buttons did it is not known.

## Run 157 (KERNEL + SYSTEM): the GPU service starts; the OpenGL ES test never ran

- KERNEL and SYSTEM. `J3_GL=1 J3_GPU_TEST=1 J3_BATTERY=1 J3_CPUS=2 J3_MEM=big`. boot.img sha256 `0c4e44ae...28c5`,
  rootfs sha256 `68ea396c...dc37`. 6811 SYSTEM blocks changed. Probe and j3touchd unchanged.
- **Kernel service (`tools/xnushim_j3/mali.c`, from m0xnu's `gpu.c` and `mali400.c`):** three minutes after the
  display starts, when the contact test has passed, it offers the GPU through Apple's `SGXDriver543` class. Two
  pixel processors, polling, jobs run in order on a kernel thread. Each program gets 56 MiB of the 448 MiB at
  `0xa0000000`, RAM that iOS does not use. Only `j3gltest` may open it; iOS still draws with the CPU.
- **Library:** Mesa 2860cb49 with m0xnu's lima patch and iOS glue, built on the Mac (`gpu/ios-gl`), installed as
  `Mali400GLDriverEX.bundle`. All 239 functions it needs exist in this iOS version (checked in the dyld cache).
- **Test (`gpu/ios-gl/j3gltest.c`):** through iOS's own OpenGLES.framework: clear, shaders compiled on the phone,
  texture, blending, depth, 60 full-screen frames of four see-through layers, then a turning cube at the bottom
  of the screen for two minutes. Log: `/var/mobile/Library/Logs/J3GL.log`, each step written before it runs.
- `com.j3.gltest.plist` reuses the disabled `com.apple.OTACrashCopier.plist` file, so that root owns it.
- Removed from SYSTEM to make room: `/usr/standalone/update/Trek.Release.bbfw`, the iPhone 4S modem firmware.
- Trust cache: 20 hashes, each once. j3gltest `5b82870bf98f2585f3beab367f1cb2478b666445`, bundle
  `68e0fdc40305f920e290acc459352238a0d1ed09`.
- Proven on the Mac only: page tables reach the pool and nothing else; jobs for missing processors or with output
  outside the program's memory are refused (`tests/mali_test.c`).
- Guesses: libGFXShared loads our bundle; memory mapped write-combined reaches the GPU in time on two cores;
  the slowest GPU clock (153.6 MHz) is enough to be useful.

Result (var160, photo IMG_1267):

- **Proven:** the contact test passed and the kernel service started without an error (`GPU 05 OK 0000` on the
  screen, step 5 error 0 in the log). iOS and touch kept working normally with the service there.
- **The test program never started.** Neither of its log files exists. Cause: launchd refuses added services that
  are not allowed in `com.apple.jetsamproperties.N94.plist` (known since Run 142), and `com.j3.gltest` was not.
- So nothing is known yet about the library, OpenGL, or drawing through the new service.

## Run 158: Mesa starts and clears a picture on the Mali, then the test program crashes (var161)

- SYSTEM only: `com.j3.gltest` added with `tools/iosbin/allow_daemon.py`. KERNEL is unchanged. Rootfs sha256
  `b6022354...30a2`.
- Proven: the test program starts, opens the kernel service, maps its 56 MiB (0 errors in the memory check), iOS's
  OpenGLES loads our bundle, a context is made (`Mali400`, `OpenGL ES 2.0 Mesa 27.0.0-devel`), and a clear is right at both
  checked points: 1 job, 0 failed, no page faults. Touch and iOS stayed normal.
- The bottom line stayed on `GL 4 shaders`. Process lists show `j3gltest` before that and never after: it crashed, it did
  not hang.
- Not known: where. The first C++ code in the bundle runs in this step (a guess at the cause, nothing more).
- TWRP shows the power chip's clock at 2015-01-01 10:34: it was reset, so it does not hold the real time.

## Run 159: real clock works; iOS kills the graphics test at its memory limit (var162)

- Mesa's C++ built with `-fno-exceptions`, crash reports in `j3gltest`, clock from the power chip.
- Proven: the clock (below). The test's last log line is `compile`; its crash handler wrote nothing and the process was
  gone, so it was not a normal crash. All 2246 signed pages of the library are intact.
- **Cause, very likely:** `com.apple.jetsamproperties.N94.plist` gives every daemon without its own entry 5 MB. The
  test had none, and compiling a shader needs much more. My mistake in Run 158. Not proven until a run gets past it.

## Run 160 (flashed 23 Dec 13:29): graphics test passes, power button, wake and flashlight work: test with 200 MB, screen off and wake, power button, flashlight

- `allow_daemon.py` takes a memory limit; `com.j3.gltest` gets 200 MB.
- **Screen off** (`disp.c`): iOS shows an empty frame and then asks for display power off (IOMobileFramebuffer slot 277,
  `+0x9b8`/`+0x9bc`). The port ignored both, so the last picture stayed. Now both paint the screen black, and the
  next real frame lights it again. The panel and its controller stay powered; `[J3B]` current will show the cost.
- **Power button** (`j3touchd`): sent to iOS, but only if the kernel accepted `SleepDisabled` on IOPMrootDomain, because
  full system sleep ends in `exy_ml_arm_sleep_hook`, which stops the phone. Touches are dropped while dark.
- **Automatic lock** (`j3probe`): allowed once the screen has gone dark and come back in the same run.
- **Flashlight**: `AVFlashlight` in SpringBoard is answered by `j3probe`, which passes the level to the kernel
  (service in `mali.c`, selector 50, SpringBoard only, so from about 3 minutes after the display starts). `battery.c`
  sets the SM5701 on the battery thread, at most 100 mA, reads every register back and undoes everything on an error.
- Log: `[J3D] dark,offs,ons,requests,empty` and `[J3D] torch want,now,err,tries,regs`.
- boot.img sha256 `aa486b7d...9e96`, rootfs `1fa5305e...a4e7`.

### Run 160 result

- The graphics test passed the shaders, texture, blending and depth steps, showed `GL 8 checks: 0 wrong` and then the
  turning cube. So Mesa renders inside iOS on the Mali-400. The new memory limit was the change that mattered.
- The clock shows the right minute in US Pacific time: `/var/db/timezone/localtime` still points to `US/Pacific`, so the
  zone chosen in Setup was never saved.
- **Power button works, screen goes off.** But the bottom strip (test text and the dock behind it) stayed
  lit: while the test runs that strip is its own, and `go_dark` left it alone. Fixed for the next build: off now means
  the whole screen, and neither the test nor the debug line (which returns after 20 s without a new frame) may draw.
  After the test had closed, the dock went dark too.
- **Flashlight works**, from Control Center on the lock screen: the first driver that writes to the SM5701.
- Control Center opens by an edge swipe on the lock screen but not on the home screen. Touches do reach row 1271 of
  1280, so it is not the touch range; cause unknown.
- **Logs (var163):** the home button woke the screen both times. The torch was switched on and off twice without an error,
  and the chip's mode register was back at its old value. `SleepDisabled` was accepted. iOS asked for the automatic lock
  once and was allowed to; whether it locked was not seen.
- **Graphics test:** 3278 jobs, 0 failed. The cube takes about 1.3 ms of pixel time per frame, but a full screen with four
  see-through layers 230 ms, roughly ten times more than expected at 153.6 MHz. Cause unknown; this has to be fixed
  before iOS itself can use the chip.
- The phone was on USB power, so the log cannot say what a black screen costs.

## Run 161 (flashed, booted 23 Dec 13:54): bigger storage, whole screen dark, time zone, Control Center log

- Kernel with `J3_VAR=big` and the enlarged `/var` (below), made from var163: 9 changed blocks, everything else identical.
- Screen off covers the whole screen, also during the graphics test.
- Time zone: the `localtime` link now names the user's zone. Why Setup does not save it is still open.
- `j3probe` logs each condition for the Control Center swipe (`CC ...`). iOS also refuses system gestures while it
  thinks a folder is scrolling; whether that is the cause here is a guess.
- The graphics test measures clearing, one layer, blending, four layers and a smaller area separately.
- **Flashing mistake, repaired before the restart:** TWRP's BusyBox `dd` counts bytes in 32 bits. The volume's last block
  (1283071, past 4 GiB) went to block 234495 instead, and reading it back with `dd` wrapped the same way and looked
  right. The checksum of the first GiB did not match and showed it. That block was free and empty. `tools/j3blk.c` now
  does positions past 4 GiB; the stray block was cleared, and the first GiB and the last block verified.
- boot.img sha256 `d9ec6ee6...f4d5`, rootfs `1b9ba892...1f4a`.

### Run 161 result (var164)

- **Storage works:** iOS shows the new size; the volume has no errors after use (4866 MiB free). The clock is right.
- **Graphics chip is not slow, waiting for it is.** Clearing the full screen takes 5.8 ms. With one layer 172 ms, four
  layers 222 ms, four layers on a quarter of the area 195 ms: about 150 ms are added whatever is drawn. The driver
  polls for 8 ms and then calls `IOSleep(1)`; jobs under 8 ms (the cube, clearing) are fast.
- **Likely cause:** core 0's timer was loaded again without waiting for its busy bit. A lost load means a lost wake-up,
  which only the 250 ms check in `emmc.c` repairs. If so it slows down all of iOS. Not proven yet; Run 162 counts it.
- **Battery, unplugged:** about 345 mA with the screen on (after the test), about 268 mA with it black. The panel's black
  saves roughly 80 mA; most of the rest is not the screen.
- **Control Center on the home screen:** iOS never got as far as asking whether the swipe may begin; no `CC` line at all.
  So no rule refuses it: the edge swipe is not recognised there. Cause unknown; late timers could play a part.

### Bigger storage: 1 GiB to 4.9 GiB

- iOS shows 1 GB because md1 is only the first 1 GiB of `userdata` (4.91 GiB). `J3_VAR=big` uses all but the last
  16 MiB, which keep the crash log.
- iOS computes the disk's sector count from `pages << 12` in 32 bits, which wraps at 4 GiB; patched in `mkxnu_j3.py`.
- `tools/hfs_grow.py` enlarges the HFS+ volume. On a copy of var162 it changes 42 blocks; all 665 files are identical,
  the rebuilt bitmap matches, and macOS mounts it (read-only) as 4.9 GiB.
- `tools/pull_var.py` copies only the used blocks, so pulls stay small. Tested against a simulated phone.
- **Kernel and volume must change together.** A 1 GiB kernel would write its crash log into the big volume, so going back
  to an older kernel also needs the older `/var`.
- Still a guess: that iOS mounts and checks the bigger volume without trouble.

## Run 162 (flashed, booted 23 Dec 14:13): timer fix, and iOS on the graphics chip

### Result (var165)

- **Works: iOS draws with the Mali-400.** `backboardd` opened the driver. 11224 jobs, 0 failed, no MMU fault; 904 picture
  flips, none late, 0 copies. Everything looks right (user, slow-motion video). Normal boot time.
- User: apps open faster, swiping is better but not smooth. The power button still works.
- **Still slow:** the pixel processors take 18 to 55 ms per screen update (60 Hz needs under 17), with up to 15 jobs per
  update. The time includes the driver's 1 ms sleeps.
- **Likely main cause:** the chip runs at 153.6 MHz, its lowest setting. Samsung's device tree lists 153.6, 256, 384, 512 and
  614.4 MHz. Whether the present voltage allows more has not been checked.
- **Timer:** in the whole run 37 (core 0) and 20 (core 1) wake-ups were found late, by at most 6 ticks (0.2 ms). No long
  delays are left. That the old code really lost wake-ups was not measured, so it stays a guess.
- "The icon stretches when an app opens or closes": the whole icon is scaled to the shape of the app and faded, drawn
  cleanly. Probably iOS 9's own animation, visible because single frames stay on the screen for long.
- **Control Center on the home screen:** still not. The touches are right (they start at y = 1258 to 1270 of 1280 and go up).
  Correction to Run 161: a gesture that iOS has switched off never asks whether it may begin, so a rule can be the
  cause after all. `SBMainDisplaySystemGestureManager` switches them off while the icon list "is scrolling"; that this
  state is stuck is a guess. To log next: that state and the gesture's `enabled`.
- Not tried: holding volume down at the start.

### What changed

- **Timer:** core 0 now waits for the busy bit as core 1 and Samsung's code do. The check for late wake-ups runs every 25 ms
  instead of 250, also for core 1, and counts what it finds (`[J3F] lost0,lost1,late0,late1`).


- Plan for the first step: only `backboardd`, which puts every picture on the screen together, uses the chip. All other
  programs keep drawing their own part with the CPU. Build with `J3_GL=2`; `J3_GL=1` stays the test program.
- The chip starts 4 s after the display instead of 180 s, before `backboardd` asks for it. With volume down held while
  starting, or after any error, the service stays away; iOS should then draw with the CPU as it does now (not tried).
- `mali.c`: `backboardd` gets 112 MiB; selector 7 ties an IOSurface to the memory its finished picture is in.
- `disp.c`: such pictures are not copied. DISPC0 is pointed at them (`OSD_BASE_ADDR`, update bit 5 of `DPI_CTRL`), and iOS
  gets the previous picture back when the shadow register has changed. Counters in `j3_flips`.
- m0xnu's hooks in `gles_mesa.c` are switched off: one kept the screen from ever switching off, others stop the automatic lock
  and change the wallpaper.
- `[J3F]` also logs picture flips, pictures not ready or not taken over in time, copies, and the chip's job counters.

## Run 163 (flashed, booted 23 Dec 14:29): faster graphics chip, Control Center

### Result (var166)

- **Control Center opens** on the home screen and in apps, closes properly, and its torch button works (user). Both logged swipes
  were answered by the workaround, not by iOS.
- **Why iOS does not answer:** no rule is in the way. Gesture allowed, type 3 allowed, no folder scrolling, recognizer enabled.
  Its state was 0 (possible) once and 5 (failed) once, so the edge recognizer itself turns the swipe down. Why is open.
- **384 MHz works:** the clock switched, no failed job. The user reported no glitches or heat, but no gain either.
- **The clock is not the limit.** One full-screen job takes 20 to 43 ms at 256 MHz and 17 to 37 ms at 384 MHz; the ranges
  overlap. Other jobs take 0.2 to 0.8 ms in busy periods. Waiting for memory is the likely reason, not proven. The page flags
  (0x18f) and the two L2 settings are the same as in the m0xnu driver.
- **Pictures per second:** at best about 15 in the `[FPS]` lines looked at (their clock only counts whole seconds), so about 66 ms
  per picture, with 50 to 100 draws and up to 20 jobs. The full-screen job is roughly a third of that.
- CPU time so far: SpringBoard 44 s, `backboardd` 40 s, including the start. For about 2000 screen updates that is some 20 ms
  each, so the CPU work probably matters as much as the chip.

### What changed

- **Clock:** starts at 256 MHz instead of 153.6, 384 MHz after four minutes, back to 256 for good after any failed job. The
  selector order is from `scx35l-sp9830ied-clocks.dtsi`, which this phone's device tree includes: 0 = 153.6, 1 = 614.4,
  2 = 256, 3 = 307.2, 4 = 384, 5 = 512 MHz. The Mali platform driver of a sister model (gtexslte) starts at the
  default 256 and changes speed without changing a voltage. That the voltage here is the same as under Samsung's
  kernel is an assumption.
- **Counters** in `[J3F]`: number and time of full-screen and other jobs, separately at 256 and 384 MHz, and sleeps. `backboardd.log`
  gets one `[FPS]` line per 30 pictures with draws, jobs and reloads. Cutting the number of jobs waits for these.
- **Control Center:** `isFolderScrolling` (asks the open folder, normally the home screen itself) blocks all system gestures,
  `isScrolling` only type 13. The state corrects itself when it is read, so being stuck is less likely than thought.
  The probe now logs half a second after a swipe from the bottom edge what iOS thinks (`CC swipe`), and opens
  Control Center with iOS's own `presentAnimated:` if iOS has not and allows it. A workaround, not the cause.

## Run 164 (flashed, booted 23 Dec 14:43): show pictures sooner, measure the rest

### Result (var167)

- User: swiping is smoother, apps open and close quicker, no tearing or flicker, screen off and on works. No failed job.
- **Where a picture's time goes while swiping** (about 37 ms each, 810 pictures): 3 to 7 ms until the drawing is finished,
  **21 to 30 ms until our driver had confirmed it on the panel**, 5 to 10 ms until iOS asks for the next one. The confirmation was
  only tried at the 60 Hz tick, which has no fixed relation to the panel's own frame.
- **SpringBoard is not the limit:** its main thread was waiting in 358 of 400 samples taken during and shortly after swipes.
- **RAM is not slow:** write about 1.9 GB/s, copy 1.2 GB/s, read 1.5 GB/s. RAM clock register 0x7: the PLL made for it. This does not
  explain the 15 to 21 ms of a full-screen job.
- **The icon that stretches when an app closes** is iOS's own animation: SpringBoard has `SBIconImageCrossfadeView` with
  `setMorphFraction:totalScale:` and `stretchAnchorPoint`.
- **Wallpaper is black** (since the first home screen): the images iOS prepared in its cache are solid black. The default
  picture's name gets a suffix on screens taller than 480 points, and the iPhone4,1 files only have `default@2x.png`. Read
  from the code; the fix in Run 165 will show whether this is all.

### What changed

- **Found by reading the code:** a finished picture was only noticed at the next 60 Hz tick, and iOS was only told a full tick
  after that. A drawing of 25 ms could so take about 50 ms before the next picture was begun. Now the graphics worker
  points the display at a picture as soon as it is finished; the tick only confirms it. How much this gains is open.
- The driver does not wait for the chip at the end of a picture (all flips looked at are plain flushes), so chip and processor
  could already overlap; nothing was changed there.
- Clock: 384 MHz right after the first job.
- **Measured in this run:** `[J3F] pace` (how long pictures wait for drawing, for the display and for iOS), RAM clock
  registers (only read), `[J3R]` time to write, copy and read RAM, `[J3W]` what SpringBoard's main thread does
  during a swipe, `[BBS]` (`backboardd.log`) what `backboardd` does while drawing. The profiles cost some speed themselves; both
  stop by themselves (400 and 500 samples).
- `gettimeofday` in `backboardd` appears to count whole seconds only (every `[FPS]` time is a multiple of 1000 ms); the driver's
  statistics now use `mach_absolute_time`.

## Run 165 (boots, slightly smoother, wallpaper still black): quicker confirmation of pictures, wallpaper

- `disp.c`: after a flip the panel's shadow register is read every 2 ms. As soon as it shows the new picture, iOS is told and the
  next waiting picture starts, instead of at the next 60 Hz tick.
- `tools/add_wallpaper.py`: entry for iPhone4,1 in `DefaultWallpapers.plist` with the path of Apple's own default picture.
- Control Center workaround answers 0.12 s after the swipe instead of 0.5 s. Both profiles are switched off.
- Expected cost: the wallpaper is one more full-screen layer for the graphics chip.

Result (user report and var168):

- Swiping slightly smoother, not smooth. No failed jobs, no copies. Three log intervals: draw 2.4 to 8.5 ms, show 16 to 18 ms
  (21 to 30 ms in Run 164), iOS 11 to 16 ms per picture. Full-screen jobs 12.8, 21.5 and 23.3 ms on average.
- Proven: the list entry works. `LockBackground.cpbitmap` is now stored (none in var167) and holds Apple's picture; the small
  sample image is right too. The full-size displayed picture that iOS prepares from it is all `0xff000000`.
- From the code of `SBFStaticWallpaperView _setupWallpaperImage:treated:forceNoTreatment:`: between the two are only the
  brightness change and the gradient drawn over the picture for contrast. Which of them gives black is not known.
- Settings > Wallpaper > Choose a New Wallpaper crashes Settings (exit reason "crash"). Cause not logged. A guess: the photo
  service `assetsd` is switched off in this rootfs.
- App switcher: the app pictures look glitchy (user report, photo to follow). Cause not known.

## Run 166 (boots, wallpaper still black, swiping the same): wallpaper without the darkening step

- `j3probe.c`: the method above is always called with "no treatment", so the stored picture is shown as it is. It logs what iOS
  had asked for (`WALLPAPER`). Side effect: no gradient behind the clock and labels.
- `mali.c`: pixel core 0 counts working cycles and bus reads of full-screen jobs, to tell whether the chip calculates or waits
  for memory. In `[J3F]` they replace the RAM clock registers.

Result (user report, photo and var169):

- **Wallpaper:** the change never ran. It was attached as a class method, but this is an instance method (`no-method` in the
  log). So the idea is still untested. The prepared picture is still all black.
- **Swiping: the driver's waiting costs the time, not the chip.** Per full-screen job, pixel core 0 counted 1.2 to 3.1 million
  working cycles, 3 to 8 ms at 384 MHz, but the driver saw the end after 10 to 33 ms. After 3 ms it slept with `IOSleep(1)`;
  from the logged number of sleeps, each took 5 to 27 ms on average, and 222 ms once on an idle phone. The timers themselves
  are at most 0.2 ms late. This also fits Run 163, where a faster clock changed nothing. Only core 0 of the two is counted.
- Why a sleeping thread runs so late is not known. A guess: an idle core is not woken for it.
- **App switcher:** cards black (photo). The saved pictures of Settings, Clock and App Store are 720x1280 and completely black;
  Calculator's (640x960), and Calendar's and Maps' from before Run 162, are right. From the code: the graphics driver takes
  every 720x1280 surface for a picture for the panel and flips to it, and never writes the pixels to the IOSurface. A
  regression of Run 162.

## Run 167 (booted 23 Dec 18:47, wallpaper works, swiping and app switcher the same)

- `mali.c`: watches the chip for up to 12 ms before it sleeps. Cost: one CPU core is busy meanwhile.
- `disp.c`: measures how late the 2 ms looks at the panel come, for each core (`look0`, `look1` in `[J3F]`).
- `gles_mesa.c`: the first 6 times a new 720x1280 surface is finished, its pixels are also copied to the IOSurface. Pictures
  already saved black stay black until the app is left again.
- `j3probe.c`: wallpaper change attached as an instance method.

Result (user report and var170):

- **Wallpaper works** on both screens. iOS had asked for the treated picture (`treated=1, plain=0`).
- **Dock is plain grey.** Its blurred copy of the wallpaper is still black with a grey tint (`0xff4d4d4d`). All blurred copies are
  black. Cause not known; they go through UIKit's backdrop code.
- **Chip:** a full-screen job now ends for the driver after 5.2 to 8.5 ms, as long as pixel core 0 works (5.2 to 7.9 ms).
  It was 10 to 33 ms.
- **Swiping feels the same,** because the next step waits too: the look at the panel asked for after 2 ms came 4 to 24 ms late on
  both cores, the latest in the interval with the least load. A picture still takes 11 to 20 ms to show.
- **Where it may come from (a guess):** the kernel's timer interrupt goes through a core's whole timer list, whichever FIQ causes
  it. Before Run 162 our check ran every 250 ms and a 1 ms sleep took about 150 ms; since then it runs every 25 ms and the
  delays are below that. So the check may be what wakes iOS, and the timer chip is set later than the first entry of the list.
- **App switcher still black:** Settings and Clock were saved black again in this run. The copy only covered surfaces handed over as
  a renderbuffer; that these come as a texture is a guess.

## Run 168 (booted 23 Dec 18:57, app pictures work, stutters shorter)

- `emmc.c`: with the UI on, both cores go through their timer lists every 2 ms. Counts how often the chip is set too late, a
  deadline has passed, or the list has an earlier entry. A workaround and a test, not the cure. Cost: about 1000 more
  interrupts a second.
- `gles_mesa.c`: also copies 720x1280 surfaces handed over as a texture; the first 60 copies are logged (`copyback#`).
- `j3probe.c`: tests blur and colour matrix of vImage on a plain picture (`[J3V]`).

Result (user report and var171):

- **App pictures in the switcher work;** the home screen's card is still blank. Closing apps is quicker and the stretched icon no
  longer shows. Stutters are shorter and even, but swiping is not smooth. No stability problems.
- **Timers:** the looks asked for after 2 ms now come 0.5 to 1.5 ms late (4 to 24 ms before). The counters often found the chip set
  later than the core's next deadline, and that deadline passed. The first list entry was never earlier. Why the kernel leaves
  it so is not known; the 2 ms check stays as a workaround.
- **Own mistake:** the display's three surfaces are handed over as textures too, so every picture was copied. The driver took 62 to
  103 ms per picture (2 to 32 ms in Run 167). This hid most of what the timers gained.
- **Dock:** vImage gives right results. The blurred copies on the phone are old files of one plain colour (same file numbers since
  Run 165), used again at every start. The home card asks the same cache (`SBWallpaperEffectSnapshotCache`) for its wallpaper.

## Run 169 (booted 23 Dec 19:07, swiping much smoother, Dock right; Apple logo flashes after using the switcher)

- `mali.c`, `gles_mesa.c`: the kernel remembers which surfaces have been on the panel; the driver copies only the others.
- `j3probe.c`: removes the 11 old wallpaper copies once (marker file `j3-cleared`), so that iOS makes new ones. That these come out
  right, and that this also fills the home card, are guesses. Logs the home card's wallpaper picture (`HOMECARD`).

Result (user report, video and var172):

- **Swiping is much smoother and the Dock is see-through and blurred.** Wallpaper copies: 11 old ones removed, new ones right.
  The switcher has no blank cards any more, the home screen's included. Apps still open slowly.
- **Per picture** while in use: draw 3 to 10 ms, show 10 to 13 ms, iOS 6 to 10 ms, so about 40 pictures a second. The driver takes
  2 to 30 ms, mostly 5 to 8 (62 to 103 in Run 168).
- **Apple logo:** after a few visits to the switcher the start-up picture took over single frames, also on the home screen. Cause:
  the kernel's table held 8 surfaces, every app picture took an entry, and the display's own surfaces were thrown out. iOS then
  showed their own memory, which holds the start-up picture. Proof: shown from surface memory 0 times before the switcher was
  used, 38 of 76 pictures after.
- **Black dashes** in the lower part of app cards: one cache line long, only where the copy ended, and not in iOS's saved files of
  the same pictures. So the copy was still in the CPU's cache when the picture was read from memory (fits all of it, not proven).

## Run 170 (booted 23 Dec 19:19, Apple logo fixed; black dashes in app cards remain)

- `mali.c`: 16 entries, and surfaces that have been on the panel are kept.
- `gles_mesa.c`: writes the CPU's cache out (`sys_dcache_flush`) around the copy and before a full-screen picture is loaded.

Result (user report, photos, var173):

- **Apple logo fixed:** shown from surface memory 0 times in the whole run, with the switcher in use.
- **Dashes remain.** They are in iOS's smaller 540x960 copy of the picture, which the switcher shows; the 720x1280 file is
  clean. SpringBoard makes the small one itself (`sbf_scaleImage:`, VideoToolbox on the CPU, into an IOSurface).
- **Kernel fault found:** cache flushes from `c_bulksize_op` (here 512 KiB, set at `0x800bde22`) on empty the first-level cache by
  set and way and leave the second level to Apple's separate controller. The Cortex-A7's second level is built in and was never
  written out. `sys_dcache_flush` has the same limit, so the Run 170 change had no effect. That this makes the dashes is
  very likely (one cache line long, picture of 2 MB), not proven.
- **Home card** shows the wallpaper without icons. iOS replaces its live view by a rendered picture; that the icons are missing
  in that picture is likely, not proven.
- **Apps open slowly.** Storage gives 9 to 12 MB/s. About half of each read is probably the copy out of the uncached window, one word
  at a time (an estimate). Apps also draw with the CPU; how much that costs is not measured. The stretched icon is probably the same wait.

## Run 171 (booted 23 Dec 19:33, black dashes and stretched icon gone, smoother; home card still without icons)

- `mkxnu_j3.py`: no limit for flushes line by line (`0x800bde1a`), which reach both cache levels. The flushes in `gles_mesa.c` are out again.
- `flip.h`, `disp.c`: a picture counts as done once it is drawn and handed to the panel; the next one is handed over only when the
  panel has taken it. So iOS works while the panel switches. `tests/flip_test.c`: 60 pictures a second in the simulation, and never a
  buffer in iOS's hands that the panel still reads.
- `emmc.c`: copies 32 bytes at a time. 1,002 cases compared in an ARM emulator, with the kernel's compiler settings. Clock and commands of the
  storage chip are unchanged.
- `j3probe.c`: the home card keeps its live view (`shouldProvideHomeSnapshotIfPossible` = NO); launches logged in milliseconds.

Result (user report and var174). Storage healthy, no failed drawing jobs:

- **Black dashes gone** in new app pictures, which proves the cache fault. Stocks still showed them at first: its saved picture was
  from an early run. The new one has 0 black cache lines (counted; also 0 in Calculator and Weather). Old pictures stay until the app is used.
- **Going in and out of apps is much smoother, the stretched icon is gone, apps open slightly quicker** (user).
- **Storage:** 13 to 17 MB/s (9 to 12 before); 246 MB up to the first reading took 14.3 s instead of 19.5 s.
- **Overlapping pictures gained less than expected.** "Show" fell from about 11 to 3 ms, but "draw" and "iOS" grew by about as much in light use.
  A picture takes 23 to 29 ms in use (35 to 44 a second); Run 170 had 20 to 36 ms. The two runs were not used the same way.
  60 in the simulation left out that iOS itself needs about 12 ms per picture (its own work or waiting for its 60 Hz signal: not separated).
- **App launch:** 0.2 to 0.9 s from the request until the program exists. The time until it shows its first picture is not measured.
- **Home card:** wrong place. Run 171 changed the switcher of iOS 8 (`SBAppSwitcherController`); iOS 9 uses
  `SBSwitcherMetahostingHomePageContentView`, whose `_usesSnapshots` is YES on old chips and hides the live icons after the animation.
- News did not quit within 5 s when closed from the switcher, so iOS ended it. Cause not known.

## Run 172 (booted 23 Dec 19:50, home card works; app launches measured; kernel clock fault found)

- `j3probe.c`: `_usesSnapshots` = NO in `SBSwitcherMetahostingHomePageContentView`, so the home card should keep its live icons.
- `j3probe.c`: `APP_READY` in the log when an app has answered its first scene update (`didActivateForScene:transactionID:`), so a launch splits into
  "start the program" and "the app gets ready".
- `gles_mesa.c`: the `[FPS]` lines end with `cpu=`, the processor time of the drawing thread for 30 pictures. The rest of the time it waits.
- The driver's own lines in Run 171 show 46 to 52 pictures a second in the last seconds. The slower stretches (15 to 30) draw much more; probably apps
  opening and closing, not proven.
- Kernel code unchanged; it is rebuilt only for the new program hashes.

Result (user report and var175). Storage healthy, no failed drawing jobs:

- **The home card shows the app icons** (user).
- **App launches** in ms, "start" until the program exists, "ready" until its first scene update is answered. The apps were closed between the rounds:

| App | First: start + ready | Second: start + ready |
|---|---|---|
| Settings | 271 + 770 = 1041 | 253 + 679 = 932 |
| Clock | 167 + 1353 = 1520 | 125 + 793 = 918 |
| Calculator | 536 + 699 = 1235 | 405 + 532 = 937 |

- **Storage is not what makes the second round slow:** 24 KiB read from 102 to 110 s, which covers the second launches of Settings and Clock,
  and nothing from 110 to 118 s (Calculator). What fills the time (work or waiting) is not known. The user found Calculator the slowest; its "start" is.
- **`cpu=` was useless:** the kernel only counts whole seconds there, which led to the next point.
- **Kernel clock fault (proven in the code):** the kernel turns ticks into microseconds by dividing by "ticks per microsecond". At 32768 Hz
  that is 0, and its divide routine (`0x80392ff0`) answers 0 when dividing by 0 (`0x803931e8`). So the microseconds are always 0, in
  `absolutetime_to_microtime` (`0x800cb698`), `clock_get_system_microtime` (`0x800cb658`) and about 100 copies of the same calculation.
  Programs see whole seconds too (`gettimeofday`, noted earlier). Apple's timers that use dates may fire up to a second off.
  Whether this slows launches or drawing is a guess.

## Run 173 (booted 23 Dec 20:00, clock fixed; launches are held up by busy cores; stopwatch digits flicker)

- `taps.S`, `mkxnu_j3.py`: when the kernel's divide routine divides a number below 32768 by 0, it answers `ticks * 15625 >> 9`. All 110 places
  found that turn ticks into microseconds with this value go through it. Run in an ARM emulator on the finished kernel: 406 times exact (0 before),
  3,000 ordinary divisions unchanged. `tests/clock_test.c` checks the formula for every tick.
- `mkxnu_j3.py`: `commpage_set_timestamp` leaves the programs' copy of the time empty, so `gettimeofday` asks the kernel. A little slower per call.
- `emmc.c`, `j3probe.c`: every 2 ms, is each core idle, in a program or in the kernel; during a launch also the address it is at (`[J3L]` lines).
- `j3probe.c`: `CLOCK us=` shows whether programs now see microseconds. The `cpu=` numbers of the graphics driver should work too.
- Setting the time still drops the fraction of a second (it multiplies by the same 0); at most one second off, as before.

Result (user report and var176). Storage healthy, no failed drawing jobs:

- **Clock fixed:** programs see microseconds (`CLOCK us=` differs in every line), and the `cpu=` numbers work.
- **The cores are busy during launches, not waiting.** 1,900 looks during 7 launches: idle 19 %, programs 34 %, kernel 46 %.
- **Much of the kernel's share is our own drivers waiting in tight loops**, found by comparing the addresses with this build's code:

| Where | Share of both cores' time in the launches |
|---|---|
| `mali.c` worker, asking the graphics chip whether it has finished | about 17 % (a third of one core) |
| `emmc.c`, waiting for the storage chip | about 8 % |
| `touch.c`, waiting for the touch chip | about 2 % |

  The graphics wait (`SPIN`, up to 12 ms) dates from when sleeps came 4 to 24 ms late; since Run 168 they are 0.3 to 1.9 ms late. How much
  faster launches get without it is not known: one busy core is enough to hold a launch up.
- **Drawing thread:** about 7 to 9 ms of processor time per picture while swiping, at 45 to 59 pictures a second in the last stretch.
- **Stopwatch:** the digits flicker back to older ones, but Lap shows the right time (user), so counting is right and the picture is wrong.
  Cause not known. Before this run the clock only had whole seconds, so it may be older. Suspects: a picture buffer with old content in a
  part that was not redrawn, or an old version of the app's own picture of the digits.

## Run 174 (booted 23 Dec 21:44, driver sleeps as planned; about the same to use, stopwatch still flickers)

- `nap.h`, `mali.c`: the worker sleeps first, for the shortest time the last four pictures of that kind (full screen or smaller) took, less 3 ms;
  then it watches closely as before. Pictures under 4 ms are only watched. `tests/nap_test.c`: never past the expected end, even if a sleep
  takes 2 ms longer than asked. A picture that is quicker than the last four can still be noticed late.
- `j3_mali_perf[9]` counts the sleeps, and in its upper half the times the chip was finished first.
- Not changed: **touch** (waits of about 0.02 ms per byte, sleeping would delay every touch) and **storage** (at most 32 KB at a time, about
  1.4 ms, too short to sleep; larger reads would be needed).
- Only the kernel changes; the system image is the one of Run 173.

Result (user report and var177). Storage healthy, no failed drawing jobs:

- **It sleeps:** 1,231 sleeps up to the last log line; in 38 of them (3 %) the chip was finished first, so those pictures were noticed late.
- **Graphics driver during launches:** about 12 % of both cores' time, 17 to 18 % in Run 173. Programs got 48 % instead of 34 %. Only 2 launches
  were caught this time (421 looks; 7 launches and 1,900 looks before) and not the same apps, so this is a rough comparison.
- **Launch times did not clearly change:** Settings 1,007 ms (1,053), Clock 900 ms (949 and 901). "About the same, maybe slightly better" (user).
  So the driver was not what holds launches up; most of the time is now programs' own work.
- **Stopwatch still flickers.** The driver's lines show it at 29 pictures a second, one drawing job each. Cause still not known.

## Run 175 (booted 23 Dec 22:08): changed app pictures are copied again, but that was not the stopwatch fault; a timer that ends restarts SpringBoard

- User: the digits flicker all the time, only the digits, also with Control Center open.
- **Not the cause:** the Clock app picks its last digits partly at random; run in an emulator that steps back at most 0.02 s, about once a second or
  less. The picture hand-over in `disp.c`/`flip.h` keeps the order. Memory of apps is never read by the chip directly (selector 10 does not exist here).
- **Fault found in our graphics driver, from QuartzCore's code:** `bind_image_impl` links a surface to a texture only the first time. When the
  picture changes, `Image::update_iosurface` only locks and unlocks the surface, which raises its seed. Apple's chip reads the surface itself;
  our texture is a copy, and nobody looked at the seed when it was used again. An app that draws into a few pictures in turn gets old ones.
  That this is what the stopwatch shows is very likely, but not proven until it has run.
- **Change:** `gles_mesa.c` compares the seed before every draw and copies again if it differs, not for pictures the chip draws into itself.
  `tex_fresh.h`, `tests/tex_fresh_test.c` (three pictures in turn: 297 of 300 old before, 0 after). `[FPS]` lines count the copies: `up=`.
- Cost: one more copy per changed picture. Other things that change often (labels, progress bars) may have had the same fault.

Result (user report and var178). Storage healthy, no failed drawing jobs:

- **Stopwatch still flickers, and `up=` stayed 0 in the whole log.** So no linked picture ever had a newer seed, and the "very likely" above was wrong:
  the digits do not come this way. The gap in the driver is real by QuartzCore's code but had no effect here; the change stays in, it costs little.
- Also looked at and not the cause: `lima_transfer_map` with DISCARD_WHOLE_RESOURCE does not report new memory for textures, but texture
  updates only use DISCARD_RANGE.
- **Timer: the screen freezes, goes black and iOS comes back** (user). Proven from the log: SpringBoard stops itself at 22:12:08,
  `-[SBSoundController _playAVItem:forSound:]`, "Failed to create AVController", because `mediaserverd` (sound) is switched off.
  Only SpringBoard restarted (pid 15, then 50); kernel and backboardd ran on. Alarms probably do the same (not tested).

## Run 176 (booted 23 Dec 22:19): timers end with their message; one picture of the digits stays at its first content

- `j3probe.c`: `-[SBSoundController _playAVItem:forSound:]` is skipped while there is no sound service, so SpringBoard should no longer end itself
  when a timer runs out. Log line `SOUND skipped`. Whether the alert then appears is not known yet. Other kinds of sound take other ways and
  are not changed.
- `bb_record.h`: after 60 small pictures in a row 40 are recorded, at most 4 times (`[REC]` lines): uploads, the memory the chip draws from,
  and the finished picture in 16 bands, each as a check number. A number that comes back means old content; the first place where that happens
  is where the fault is. The order in which the panel shows the pictures is not recorded.
- No fix for the flicker in this build. While it records, the stopwatch may run a little less smoothly.

Result (user report and var179). Storage healthy, no failed drawing jobs:

- **Timer fixed:** "Timer Done" appears, `SOUND skipped` is in the log, SpringBoard keeps running. No sound, as expected. Alarms not tested.
- **Digits:** the timer changes between 1:00 and the current number, down to 18 s and probably to the end (user). So one of at least two pictures
  keeps the content it had first, and the other one is right.
- **The recorder never started:** it asked for an upload in every picture. With one stuck picture there are pictures without one.
- **Run 175's change was switched off by a mistake in it.** It took the seed that `IOSurfaceLock` gives back. IOSurface's code shows that this is
  only a note of the surface's last *unlock in the same program* (+0x48, written nowhere else), so 0 at the first copy, and 0 meant "never
  copy again". That is why `up=` stayed 0, and Run 175's "the digits do not come this way" was wrong. `IOSurfaceGetSeed` reads the shared, real one.
- The older check that skips unchanged surfaces used the same number and can skip a changed one.
- Still a guess until it has run: that the stuck picture is such a surface.

## Run 177 (booted 23 Dec 22:28): stopwatch and timer digits are steady

- `gles_mesa.c`, `tex_fresh.h`: the seed now comes from `IOSurfaceGetSeed`, for the new copy and for the older check that skips unchanged
  surfaces. At most one new copy of a texture per picture of the screen.
- `tests/tex_fresh_test.c` now behaves like iOS (the lock gives only our own last seed): 297 of 300 old pictures with Run 175's code, 0 now.
- `bb_record.h`: starts when at least every fourth of 60 small pictures brings an upload (3 times), and once after 240 without any. Records the
  memory of all larger textures drawn, not only of uploaded ones.
- To check: digits steady, `up=` above 0, swiping not slower.

Result (user report and var180). Storage healthy, no failed drawing jobs:

- **Digits steady in the stopwatch and the timer** (user). Cause proven: an app draws into two surfaces in turn, and our driver copied each only once.
- **Recording:** the number (568x172) and the hundredths next to it (185x53) each use two textures in turn (132 and 5, 133 and 123). Every picture brings
  new content for one pair, and the chip's memory and the finished picture change with it. `up=` rose to 215.
- **Speed:** no loss seen in this short run: 52 to 55 pictures a second in the swiping stretches, about 5 ms of processor time a picture. The user did not compare.
- **Maps** opens with its buttons but shows no map (user). Either OpenGL, which apps may not use yet, or the missing network. Nothing in the log about it.

## Next: the graphics chip for apps

- One program first (Maps), with the copying route that `gles_mesa.c` already has for apps; then all apps, with protection against programs that
  crash or misbehave; then drawing straight into the app's surface (selector 10).

## Run 178 (booted 23 Dec 22:38): Maps draws with the graphics chip

Flashed to KERNEL and SYSTEM and read back correctly at 22:38. What was changed:

- **Access:** the kernel lets Maps use the chip, no other app. Finished pictures go to the app's surface by copying (no selector 10 yet).
- **Protection of the screen:** an app has at most 3 jobs waiting, a job is stopped after 0.5 s (screen: 2 s), after 3 failed jobs the app gets no
  more, its failures no longer count for the chip's clock or the screen's error value, and its geometry jobs must stay in its own memory.
- **Clean-up:** Apple's `clientClose` only ends a connection if the field at +0x90 is set, which our start function never did. So a closed connection
  probably never gave its memory part back. Now set; read from the code, not yet seen working.
- **Log:** an app writes `Library/Logs/j3gl.log` in its own folder. The stopwatch recorder is removed.
- **Open:** whether the app sandbox allows the connection; whether Maps draws anything without a network; memory parts are not cleared between apps
  (needed before more apps get access).

Result (user report and var181). Storage healthy, no failed drawing jobs, everything else still works (user):

- **Proven: the first app that uses the chip.** The app sandbox allows the connection. Maps got its own 56 MiB, made two OpenGL contexts and handed over two
  finished 720x1280 pictures without an error. The logged pixel is a light beige (fa f5 eb), probably the empty map's background.
  The user saw "maybe" a different background colour. No map contents: there is no network.
- **Clean-up seems to work:** Maps was started four times, and the fourth start still got the first memory part for apps. Only the last start's log is kept,
  so that the earlier ones had it too is an assumption.
- **Not shown yet:** steady drawing in an app (two pictures only), its speed, and what happens when an app's job fails.
- Maps takes about 1.3 s to open (2.2 s the first time).

## Run 179 (booted 23 Dec 22:49): all apps may use the graphics chip, the cube stays black

Flashed to KERNEL and SYSTEM and read back correctly at 22:49. What was changed:

- **Access:** every program except SpringBoard may draw with the chip, up to six at a time. Limits as in Run 178.
- **Wipe:** when a program closes its connection, its 56 MiB are cleared (`bzero_phys`, 0x800c0f5c) before the next one gets them. The time in ms is in
  the upper half of the `init` word of `[J3F]`. Not covered: what was in memory before the phone started.
- **Cube** (`tools/cube`): a turning cube in a normal app window, with pictures per second below it. It takes the place of the program in Tips.app:
  iOS keeps its app list in a database that is not rebuilt at every start, so a new app would need a change on /var. Tips does nothing without a network.
  Its log is `Library/Logs/j3cube.log` in its own folder.
- **Speed of an app:** `[APP]` lines in `j3gl.log`: time for drawing and copying, waiting for the chip and handing over, every 60 pictures.
- **Open:** all apps share one set of page tables in the chip, and only the places a job writes to are checked, not what it reads. So a hostile app
  could still read other programs' graphics memory. Own page tables for each app are needed before foreign apps are installed.

Result (user report and var182). Storage healthy, no failed drawing jobs:

- **Works:** scrolling feels the same and all other apps that were tried work (user). Maps draws as in Run 178.
- **The wipe works and is quick:** about 90 ms for 56 MiB after an app closes. The next app got the same memory part again.
- **The cube stayed black with "Starting" (user). Cause proven, a mistake in the cube app, not in the driver:** context, 720x1280 storage and both
  shaders were fine (GL error 0), but the timer for the pictures never fired. `CFRunLoopAddTimer` compares the mode with `kCFRunLoopCommonModes` by
  address, and the app passed a string of its own with the same text. It now uses iOS's own constant.
- **Still open:** steady drawing in an app and its speed.

## Run 180 (booted 23 Dec 23:00): the cube turns, but flickers to black

- Only the cube app is new (its timer uses iOS's own run loop mode, and it logs its first picture), and the kernel has its signature. Flashed and read back correctly at 23:00.

Result (user report and var183). Storage healthy, 0 of about 10,400 drawing jobs failed:

- **Steady drawing in an app works:** the cube turns, all sides are solid. 17.4 to 18 pictures a second.
- **It flickers to black (user). Cause found in the code and the counters:** while the cube runs, iOS shows some pictures with the app's surface as a
  display layer of its own ("detached"): 378 of 782 pictures in one stretch bypassed our graphics driver, always 0 before. `exy_clcd_swap_begin` shows
  only the first layer, so the screen changes between the cube and the rest of the screen with a hole. That the hole is what the user saw as black is
  an inference.
- **Fix to try:** iOS has a switch, `CA_DISABLE_DETACHED`. `init_debug` in QuartzCore turns it into debug flag 0x100000, and
  `CA::OGL::detach_contents` leaves early when that bit is set (byte +0xfa of the context, bit 4). To be set for backboardd in its launchd plist.
- **Speed:** 57 ms a picture, nearly all of it "draw+copy"; waiting for the chip after that 0. Probably the processor reading the finished picture from the
  chip's uncached memory; drawing and copying are not measured separately. Drawing straight into the app's surface (selector 10) would avoid the copy.
- The cube's log showed garbled numbers (a name clash in its log macro); fixed.

## Run 181 (booted 23 Dec 23:09): no separate display layers, the flicker is gone

- `com.apple.backboardd.plist` in the system image now has `EnvironmentVariables: CA_DISABLE_DETACHED=1`, so that iOS puts everything into one picture.
- The cube's log macro is fixed. Graphics driver and kernel code are unchanged. Flashed and read back correctly at 23:09.

Result (user report and var184). Storage healthy, 0 of about 53,000 drawing jobs failed:

- **The cube no longer flickers, everything else seems normal** (user). No picture bypassed the graphics driver any more (copies 0; Run 180: up to 378).
  This confirms the cause.
- **The cube is slower: about 11 pictures a second** (Run 180: 17 to 18), as every picture now goes through the driver in both programs:
  - in the app 62 ms a picture for drawing and copying out of the chip's memory (still not measured separately);
  - in backboardd roughly 45 to 50 ms of processor time a picture, mostly copying it back into the chip's memory (30 screen pictures with 22 to 29 new
    app pictures took 1.4 to 1.6 s of processor time, normally about 0.1 s).
- **Next:** let the chip use the surfaces themselves. First only reading (backboardd, helps every app), then drawing (apps).
- **Wi-Fi started (Mac only):** chip, power, GPIOs and start-up steps found, and a driver for the same iOS version to adapt. See `docs/WIFI.md`.

## Run 182 (booted 23 Dec 23:33): black screen, the chip was not allowed to draw

Why: in Run 181 backboardd spent about 45 to 50 ms of processor time on each picture of the cube, mostly copying it.

- **Kernel (`mali.c`):** new commands 12 and 13 for backboardd only. The chip gets read-only access to an app's picture (at least 65,536 pixels,
  at most 4 MiB, 24 at a time). The memory is held until backboardd has let go and the chip has finished every job up to then. Places not in
  use show an empty page, so a late read cannot fail a job. Before each use the CPU's caches for the picture are written to RAM.
- **OpenGL library:** uses this for large app pictures; if the kernel refuses one, it is copied as before. The `[FPS]` lines in backboardd's log
  now show `copied=number/ms direct=number/ms refused=number`.
- Apps still copy their finished picture out of the chip's memory; that is planned for a later run.
- The Wi-Fi power-on test is not in this build: it was done from TWRP, and the chip answered (`docs/WIFI.md`).
- **To watch for:** stripes or old picture parts in apps, memory running low, failed jobs.
- boot.img sha256 `f600a22a358a2dbd4243bd41d3bb458953cf94817bc14187fca2f808b64acd50`, library hash `2ef39a30b9224972da2d493af5d3cbb26dceb88a`. All host tests pass.

**Result: Samsung logo, start-up text, then black.** iOS itself went on: SpringBoard finished starting and volume up + home still led to TWRP.

- **Proven (backboardd's log):** the kernel refused the picture jobs (`PP err=0xe00002c2`, about 9,600 `pp job error` lines); none ran.
  The first one wanted to write to `0x40000000`, the read-only window for app pictures. iOS loads the screen's own pictures the same way as app pictures and
  only afterwards says that it will draw into them, so the new code had shared them too. The check of the write address worked.
- Nothing is known yet about speed or about reading app pictures directly. Storage is healthy.

## Run 183 (booted 23 Dec 23:41:27): the chip reads app pictures directly, the cube is half as fast again

Only the OpenGL library changes, plus its hash in the kernel.

- A surface that backboardd draws into is remembered and never shared. If it was shared already, its picture moves to the chip's own memory before
  the first drawing (`own_target` in `gles_mesa.c`; the log then says `target ... was shared`).
- boot.img sha256 `a91c4e49a33da8ac0a32cf6c2f0ab1f06e31529817ec7e2ecf6dfb8f3d7b68db`, library hash `7b03f128db4a41ab60168c9d528a109cd48fa27a`. All host tests pass.

**Result: normal start, everything works again.** Cube 17 pictures a second (Run 181: 11); apps feel quicker; home screen card, stopwatch, screen
off and on are fine.

- **Proven (logs):** 0 of 28,254 jobs failed. The chip read about 500 app pictures directly, at roughly 0.5 ms of preparation each; copying one full-screen
  picture took about 45 to 50 ms. No picture was refused. While the cube runs, backboardd needs about 2 ms of processor time per picture. Nine surfaces of the
  screen had been shared first and were moved to the chip's own memory in time (`target ... was shared`). Storage is healthy.
- **What limits the cube now:** the app itself, about 58 ms per picture for drawing and copying the finished picture out of the chip's memory.
- **Still a guess:** that most of these 58 ms are the copy (they are not measured separately); that memory is always given back (no refusals and
  no crash, but not measured directly).
- **Wi-Fi, from TWRP on the same evening:** the chip ran its first program and reported its number, `0x233102` (`docs/WIFI.md`).

## Run 184 (booted 23 Dec 23:55:19): app pictures drawn in place, the cube runs at 56 pictures a second

Why: in Run 183 the cube needed about 58 ms per picture for drawing and copying.

- **Library:** an app still draws in its part of the chip's memory; the chip then turns the finished picture the right way up and writes it into
  the app's own picture (code from m0xnu, never active here before). If the kernel refuses the memory, the picture is copied as before.
- **Kernel, command 10, apps only:** at most three pictures per app and eight in all, kept in place until the chip has finished. Before each
  job: the output must be a plain 32-bit picture, and every line of it inside a picture that this app has registered. SpringBoard has no access.
- The CPU now also forgets its cached copy of such pictures, so that old lines cannot land on top of what the chip has drawn.
- App log: `[APP] ... direct N` = how many of 60 pictures went this way.
- **To watch for:** the cube black, upside down or with stripes; faults in Maps.
- boot.img sha256 `61d90e24feada7d1a381b9690674b7c5aaeeff07413907ca2fc766f6033d6c80`, library hash `a2c49a808ff3db347249b51897a228221e5a27e9`. All host tests pass.

**Result: the cube shows 56 (Run 183: 17), right way up. Other apps work. New fault: stripes for a moment when the cube is swiped away to close it.**

- **Proven (logs):** 0 of 31,904 jobs failed; 60 of 60 pictures went the direct way, no picture was refused. The app now needs 1.2 to 1.8 ms per
  picture instead of about 58; the whole chain runs at 56 to 58 pictures a second, about as fast as the screen. Storage is healthy.
- **Bug found in Maps' log:** when an app draws and flushes before it presents, the library first writes the unfinished picture into the surface that it
  handed over last, which is still on the screen, and only then into the new one (`zc#3` and `zc#4`). It costs a second full-screen pass, and the
  screen can show parts of two pictures. The cube's log does not show this in its first pictures.
- **Still a guess:** the cause of the stripes. The user believes that they were as wide as the screen, but is not sure. Nothing in the logs marks the moment.
- **Wi-Fi, from TWRP on 24 December:** the chip's main firmware starts and signals "ready" (`docs/WIFI.md`).

## Run 185 (booted 24 Dec 00:07:13): stripes gone; no drawing into a picture that was handed over, copies wait for the chip

For the stripes when the cube is closed, and for the bug in Maps' log. Only the graphics library changed.

- **A clue in Run 184's log:** in one stretch of about 5 s backboardd copied about 90 pictures with the CPU, in all 2 s, instead of letting the chip read
  them in place. The app hands its picture over while the chip may still draw it, and such a copy did not wait. That this is the stripes is a guess.
- **Copies wait:** before backboardd copies a large picture, it waits until the chip has finished every program's jobs.
- **Fewer copies (guess):** pictures that the screen's program draws into are never shared; they were remembered by address only, and an address
  can come back for an app's picture. Now the surface's number must match, too.
- **Layers:** an app's flush or finish before presenting no longer writes into the surface that it handed over last.
- **New in the logs:** `[GL] big copy#N` with the reason and the waiting time (first 60), and `kept back N` in the app's line.
- **To watch for:** the cube's stripes and speed; Maps; the app switcher.
- boot.img sha256 `ffae41e81a62d81118fdca208af3913b643172f501d42e11c0826b41bb42c02e`, library hash `5b1ce40d23bde82cc3809a8093d43b338cf084f9`. All host tests pass.

**Result: no stripes when the cube is swiped away, the cube still shows 56, the app switcher is right. Maps now shows its compass. New fault: thick
black blocks flicker at the very bottom of Maps, only while the map moves; not noticed in earlier runs.**

- **Proven (logs):** 0 of 36,459 jobs failed. In the whole run backboardd copied only 20 large pictures with the CPU, and all full-screen ones among them were
  pictures that it draws into itself. Surface numbers do come back at new addresses, and addresses for new surfaces.
- **Very likely, not proven:** the stripes came from app pictures that were taken for such targets and copied while the chip was still drawing.
- **Maps:** each of its pictures is flushed once before it is presented (`kept back 60` of 60), so the bug from Run 184's log affected every picture.
  17 to 30 pictures a second now.
- **Black blocks, ruled out:** the chip running out of working memory (the kernel counts that as a failed job; there were none).
- **Black blocks, still open:** whether they are in Maps' own picture or in the translucent bar that backboardd draws over it. A video should show it.
- **A video of the black blocks:** the map is right; for one frame the translucent bar at the bottom is only partly drawn, with the staircase edge of the
  chip's drawing order. So the screen shows a picture while the chip still draws it; Maps' own picture is not the cause.
- **Wi-Fi, from TWRP on 24 December:** the radio settings are sent without an error (`docs/WIFI.md`, step 3b).

## Run 186 (booted 24 Dec 00:25:22, KERNEL only): Maps' bar is solid; the chip does not draw into a picture that the panel still reads

Only the kernel changed. For the flicker at the bottom of Maps.

- **Likely cause:** since Run 171 (see `flip.h`) iOS may go on as soon as a picture is handed to the panel, while the panel still reads the one before. That is safe with
  three buffers in turn; the first 24 pictures in Run 185's log use only two. The panel reads from top to bottom, so the fault shows at the bottom.
- **Change:** before a job of the screen's program, the chip waits while the panel still reads the picture that the job draws into (at most about 40 ms).
- **Test:** `tests/flip_test.c` now also runs with two buffers and checks that every such case is noticed.
- **New in j3probe's words:** jobs that waited, the longest wait, and jobs into the picture that is shown (`runlog.py`: `front`).
- **To watch for:** Maps' bar; whether swiping stays as smooth.
- boot.img sha256 `d553d8bc780c4d7e4c5c316aa99313a546d0748a798ed4ed29678d94a25475ac`; SYSTEM as in Run 185. All host tests pass.

**Result: no flicker in Maps, everything else as before.**

- **Proven (logs):** 368 of the screen's jobs had to wait, up to 15.5 ms; the screen changed 2,563 times in all. None drew into the picture that was shown.
  0 of 28,635 jobs failed. So iOS does start on a picture that the panel still reads; without the wait the chip drew into it.
- The cube still runs at 56 to 58 pictures a second.

## Run 187 (booted 24 Dec 00:33:44): iOS's kernel starts the Wi-Fi chip

Wi-Fi part 4a: power and the first small program. No network yet.

- **`tools/xnushim_j3/wifi.c`:** once, three minutes after the display starts, in its own thread: supply `vddcon` on, 32 kHz clock, reset, then the
  first program over serial port 0 as in TWRP; then everything off and the clocks as they were. It gives up if the chip does not answer.
- **Careful with the power chip:** only the switch bit of `vddcon` changes, after a look that it is off; the voltage only if it is not between 1.6 V
  and the value that Samsung's kernel had set while the chip worked. Off is tried three times.
- **Checked in TWRP (reading only, chip off):** the pins of the serial line, the clocks and the reset line are as in Samsung's sources.
- **Firmware:** built in only with `J3_WIFI=1`, from `fw/wifi/` (not in this repository).
- **`tests/wcn_test.c`:** the frame code against the chip's own answers from TWRP.
- **New in j3probe's log:** `[J3W]`; expected `000c0008 53505244` (8 = all done, 12 answers, "SPRD").
- **Build options:** `J3_WIFI=1 J3_VAR=big J3_GL=2 J3_GPU_TEST=3 J3_BATTERY=1 J3_CPUS=2 J3_MEM=big`.
- boot.img sha256 `03ed9d5b7e2edf4868aa260bcb9d5065ec26cd237e5a23f3906471418e6ccc01`, j3probe hash `dc21c9b0439ab5e9f09f096c0ce4bfb7f5b73bea`. All host tests pass.

**Result: works. `[J3W] 000c0008 53505244 ecf7ccf7 ecf70140 2001208a 00000014 007303e5`; the user noticed nothing.**

- **Proven:** version "SPRD", all 12 answers, no error, in 1.0 s (115 bytes received). iOS's kernel can switch the chip on and load its first program.
- **Supply:** only bit 13 of the switch register changed (`ecf7` to `ccf7`), and it was `ecf7` again afterwards. The voltage was at 1.6 V already (`140`), so it was
  not written. The pins were as in TWRP; the serial port's clock was at its 26 MHz source and was put back to it.
- 0 of 266,497 drawing jobs failed; storage healthy.

## Run 188 (booted 24 Dec 00:49:02, KERNEL only): iOS's kernel asks the Wi-Fi chip for its number over SDIO

Wi-Fi part 4b. Still no network.

- **`tools/xnushim_j3/wifi.c`:** after the first program (Run 187) the chip stays on, the kernel starts the chip's own SDIO controller (`0x20400000`,
  400 kHz, one data line), looks for the chip (CMD5, CMD3, CMD7), switches its function 1 on and asks for its number, as TWRP did. Then
  everything off as in Run 187. Every wait has an end; no interrupts are used.
- **The storage driver is not touched:** other controller, own 1 KiB transfer area at `0x9fe40000` (`emmc.c` uses the first 32 KiB of that megabyte).
- **Checked in TWRP (reading only):** the six SDIO pins and the clock source (76.8 MHz) are as the driver sets them.
- **`tests/wcn_test.c`:** the question is byte for byte the one that the chip answered in TWRP; command words; clock divider.
- **`[J3W]` has new words:** answers, error, step; chip number; voltages; supply and card address; controller error; channels; bytes and time. The
  text in front still names Run 187's words, because the log program did not change. Expected: `000c000c 00233102`.
- **Only KERNEL changes.** Build options as in Run 187.
- boot.img sha256 `35a93b4c20d124d3df81146b08dcf3cdf777f69d4e2e835997a442b1f088bc5f`. All host tests pass.

**Result: works. `[J3W] 000c000c 00233102 90ffff00 ecf78800 00000000 00401002 00730433`.**

- **Proven:** our own SDIO driver finds the chip (card address `8800`, one function, as Samsung's kernel does), writes the question to channel 3 and
  reads the chip number `0x00233102` from channel 12. No controller error; 1.1 s for everything, and the supply switch register reads `ecf7` again afterwards.
- One log line caught it at work (step 6, five answers); all later ones show the final state.
- 0 of 145,168 drawing jobs failed; storage healthy.
- **Not tested yet:** larger transfers, more than one data line, a faster clock, the data-ready line.

## Run 189 (booted 24 Dec 01:10:45): iOS's kernel sends the main firmware and radio settings to the Wi-Fi chip

Wi-Fi part 4c. Still no network.

- **File on SYSTEM:** `/usr/share/j3wifi.bin`, 790,528 bytes: `sc2331_fw.bin` filled up to `0xc0000`, then this phone's 4096 bytes of radio settings.
  `tools/mkxnu_j3.py` makes it from `fw/wifi/`; it is not in this repository. The kernel reads it with its own `vnode_open` and `vn_rdwr` and
  compares a sum before the chip is touched.
- **Faster:** four data lines, 19.2 MHz (24 MHz asked for; below the 25 MHz that every card must take). The chip's number is asked for again at that speed; if it does not come, the
  driver goes back to one line at 400 kHz.
- **Large transfers:** whole blocks of 512 bytes in one command, then the rest, as Linux does it for Samsung's driver.
- **Ready signal:** in TWRP's log GPIO 97 was high for less than 0.1 ms. The driver watches the line and also reads the edge that the GPIO bank
  remembers. That the bank remembers it with the interrupt off is a guess; the log says which of the two saw it. Limit 3 s.
- **Then** the settings to channel 0, 2 s wait, a look whether the chip still answers, everything off as before. Samsung's texts
  `start_calibration` and `end_calibration` go to its kernel only, not to the chip.
- **Found while building:** the transfer area is strongly ordered memory; byte writes that the compiler joins at odd addresses would fault there.
  Packets are now built in normal memory and copied in whole words (checked in the compiled code).
- **`[J3W]`:** answers, error, step (18 = all done); chip number; ms until ready, how seen, fast; supply and card address; controller error; ms for the
  firmware, channels, functions; bytes and time. Expected: `00170012 00233102` (23 answers) if the fast speed works at the first try.
- **KERNEL and SYSTEM change** (SYSTEM: only the new file). Build options as in Run 187.
- boot.img sha256 `6c650034bb8ffb50a033bb2b5a771539c70cb2d75a828e0e8abb1621dace4da0`. All host tests pass.

**Result: works. `[J3W] 00170012 00233102 00380201 ecf78800 00000000 00e00002 00730fe1`.**

- **Proven:** file read and sum right; fast speed at the first try; all 23 answers; firmware sent in 224 ms; ready signal 56 ms after "run"; settings
  written without an error; 2 s later the chip still answers. No controller error at any step; the supply switch register reads `ecf7` again afterwards.
- **The GPIO bank does remember the edge** with the interrupt off: only the latch had seen the signal, not the watched line.
- **Not proven:** that the firmware uses the radio settings; only a scan can show that.
- 0 of 80,987 drawing jobs failed; storage healthy. One of the waits for the panel took 88 ms (15.5 ms was the longest in Run 186). It came more than
  one log interval after the Wi-Fi test had ended, so not from that; the cause is not known.

## Run 190 (booted 24 Dec 01:24:50, KERNEL only): the scan was never asked for, my mistake

Wi-Fi part 4d. Still nothing in Settings.

- **After Run 189's steps:** wake line (GPIO 133) high, "open" as a station, scan of channels 1 to 13, up to 10 s of listening, "close", everything off.
- **`tools/xnushim_j3/wcn_msg.h`** (new): the main firmware's messages, after Samsung's `sc2331` driver: 1024-byte pieces to channels 0 to 2 with a
  64-byte head; answers and events on channels 8 and 9. `tests/wcn_test.c` tests it with made-up blocks, cut off at every length, and with
  20,000 random ones. The layout comes from the source only; no block of the real chip has been seen yet.
- **Amplifier supply `vddwifipa`:** off in all tests so far. This phone's kernel source names it for this chip but does not switch it on; the related
  Samsung kernel does, at 3.3 V. The driver switches it on only if it was off and set to 3.25 to 3.35 V, and off again with the main supply.
- **Privacy:** only the number of networks, their channels and the strongest signal leave the kernel, no names or addresses. The chip gets a made-up
  address (`02:4a:...`), not the phone's own.
- **Waiting for "ready"** no longer keeps a core busy, because the GPIO bank remembers the signal (Run 189).
- **`[J3W]`** (words after the first): networks, frames, signal; ready time; supplies and the chip's two codes; controller error; Wi-Fi channels, other
  data channels, flags; messages and time. Expected: step `16` (22), error `00`. Errors: `07` supply voltage not as expected, `5a` to `5e` transfer,
  `60` no answer to "open", `61` scan not finished, `62` no network heard.
- **Only KERNEL changes.** Build options as in Run 187.
- boot.img sha256 `16f33ac94c1a0c3132682f634c58f1531ea7cdc46ce750768d6c9ccf49ac2bfa`. All host tests pass.

**Result: no scan. `[J3W] 00175a12 00233102 00380201 ecf78800 00000000 00000000 00730dd7`: stopped at step 18 with error `5a`, "no free channel".**

- **Cause (proven from the source):** in register `0x840` a set bit means *busy* (`sdio_dev_chn_idle`, `check_valid_chn`). The driver took it for *free*, so
  three free channels looked like none. "Open" was never sent; the run says nothing about the radio or the message layout.
- **The supply check passed**, so `vddwifipa` was off and set to about 3.3 V, and was switched on. Both supplies read as off again afterwards.
- **No answer to the wake line** within 0.1 s. Guess: the line may have been high before, so that the chip saw no change.
- Firmware started as in Run 189 (ready after 56 ms, with the sleeping wait). 0 of 198,661 drawing jobs failed; storage healthy.

## Run 191 (booted 24 Dec 01:36:28, KERNEL only): iOS's kernel hears Wi-Fi networks; the scan does not finish

As Run 190, with two changes in `wifi.c` and `wcn_msg.h`:

- a channel is free when its bit is 0 (`wcn_free`, now with a test);
- the wake line is low before the chip gets power, and goes low and high up to five times until the chip answers. Without an answer the driver goes on
  and the log says so.
- Checked again in Samsung's driver: its "decode" functions before sending and after receiving only look at the data.
- **Only KERNEL changes.** Expected and errors as in Run 190.
- boot.img sha256 `ce482c4bdf1ec54db0f765c23d3677c30ea0176f31c34fdc5afce9df55489ab5`. All host tests pass.

**Result: the radio works. `[J3W] 00175c14 070013f1 003b0201 ecf70000 00018000 084e0007 00170c0a`.**

- **Proven:** the chip answers the wake line, "open" and the scan request (both codes 0), and reports 7 networks in 19 frames, with something heard on
  channels 1, 2, 3, 6 and 11. So amplifier, antenna path and our message layout work. That the radio settings are used well is likely, not proven.
- **Not finished:** at step 20 the chip did not answer one SDIO command (`00018000`, command timeout), about 0.7 s after the wake-up (estimate from the
  total time). The driver gave up at the first error (`5c`). Channels 12 and 13 may not have been scanned.
- **Guess:** the chip slept. Samsung's driver reads only while GPIO 132 (data ready) is high and wakes the chip again and again; ours did neither.
- The signal word was cut to 8 bits, so the strength is not known for sure. 0 of 104,180 drawing jobs failed; storage healthy.

## Run 192 (booted 24 Dec 01:49:19, KERNEL only): no more faults, but no message that the scan is done

- Reads only while GPIO 132 is high; after a second of silence it looks once anyway, in case the line does not work (the log says so).
- Wake line high until the chip answers, then low; again when more than 350 ms have passed.
- A failed transfer no longer ends it: wake the chip, go on, at most 20 times.
- Three scans, 3 s apart, to see whether the connection lasts.
- **`[J3W]` from step 18 on:** networks, frames, signal (16 bits); ms to the first fault, faults, times woken; supplies, scans done, codes; controller error;
  channels, flags; messages and time. Expected: step `16`, error `00`, scans `03`.
- **Only KERNEL changes.** boot.img sha256 `fbec94d641a67d5ad5fbb219a87ad51c813a7637d39daeaa8df6fe3d138e5a24`. All host tests pass.

**Result: `[J3W] 00176114 0710ffd9 00000004 ecf70000 00000000 09420017 001434bd`: error `61`, the first scan did not report its end within 10 s.**

- **Proven:** no fault on SDIO in 10 s of listening; the chip answered all 4 wake-ups. 7 networks again, 16 frames, channels 1, 6, 8 and 11; strongest
  signal -39 (dBm, going by its size).
- **My mistake:** the driver never made GPIO 132 (data ready) readable. Every block was read with that line looking low (flag 16), so the driver looked
  only once a second while it seemed silent.
- **Guess:** the chip had to throw messages away meanwhile, the one about the end of the scan among them. Two of the 20 messages are of a kind that the
  driver does not know; Run 191 had two as well.
- 0 of 188,223 drawing jobs failed; storage healthy.

## Run 193 (booted 24 Dec 02:00:42, KERNEL only): three scans, 11 networks, no faults

- GPIO 132 is made readable and an input; with a silent line the driver looks every 0.1 s instead of every second.
- A scan without an end no longer stops the test: always three scans, 8 s each at most.
- The log gets the numbers of the first and the last unknown message, the time of the last data, and whether the data line works.
- **Expected:** step `16`, error `00`, scans `03`, flag 32 set.
- **Only KERNEL changes.** boot.img sha256 `e375147c60f4d624e5b310f7c72a023e9a4f82a26a60ea6faaf46530b9ff44c0`. All host tests pass.

**Result: scanning works. `[J3W] 00176115 0b26ffdb 57fa003c ecf70090 00000000 29620027 2e907f59`.**

- **Proven:** three scans in 32.6 s without one fault; the chip answered all 60 wake-ups; data came only while GPIO 132 was high, so that line works.
  11 networks in 38 frames, channels 1, 5, 6, 8, 11 and 13; strongest signal -37.
- **Error `61` was wrong:** in Samsung's driver (`cfg80211_report_scan_frame`) a scan report whose first byte is 1 is the end of the scan. The driver
  skipped it and waited for another message. The numbers fit: 46 messages = 38 frames, 4 answers, 1 version report (event 144) and 3 left, one for
  each scan. That event 144 came only once is assumed; the log has only its number.
- The last data of the third scan came about 0.5 s after it was asked for: 13 channels take about half a second.
- **Fixed, not yet run:** `wcn_msg.h` takes that report as the end, with a test.
- 0 of 76,208 drawing jobs failed; storage healthy.

## Run 194 (booted 24 Dec 02:21:57, KERNEL and SYSTEM): the chip as iOS's Wi-Fi connection `en0`, networks in Settings (Wi-Fi part 5a)

iOS's own Wi-Fi service runs on this phone for the first time.

- `wifi_net.h` (new), adapted from m0xnu's driver (GPL-3.0; another chip, same iOS kernel): network interface `en0`, the two IOKit objects that `wifid`
  looks for, answers to its 802.11 requests. Its kernel addresses were compared with our kernel's symbols.
- `wcn_ap.h` (new): list of up to 32 networks with name, channel, signal and security for iOS; tested on the Mac, also with cut-off and random data.
  A network leaves the list after three scans without it.
- The chip starts 120 s after the kernel, not 180 s, does one scan, then stays on; every request of iOS for networks starts a scan.
- **Not in it:** joining a network, sending and receiving. The Wi-Fi switch stops the scans, but the chip stays on.
- **The phone's own Wi-Fi address** was read once from `efs` (mounted read-only). It is in `/usr/share/j3wifi.bin` on SYSTEM, not in the kernel image,
  the logs or this repository.
- **SYSTEM:** `j3wifi.bin` with the address, `com.apple.wifid.plist` switched on. `mDNSResponder` and `networkd` stay off until 5b/5c.
- **`[J3W]` from step 23 (`17`) on:** networks, frames, signal; what is attached (`0f` = all four), last unknown request, faults; scans done and asked for by
  iOS; controller error; requests from iOS, networks given to it; times woken, switch.
- **KERNEL and SYSTEM change.** boot.img sha256 `3829a05171615f90934e1a27cf882fcfcee762c8beea5b32d10679db51c3d56e`. All host tests pass.

**Result: our side works, `wifid` never gets to it. Wi-Fi switch grey, no address in About. `[J3W] 00170017 0305ffe7 0f000000 00010000 00000000 00000000 00050000`.**

- **Proven:** the chip stays on, `en0`, controller, interface and family are attached (`0f`), no fault. One scan, 3 networks. Requests from iOS: 0.
- `wifid` used about 85 % of a core from its start and was replaced about once a minute (4 processes in this run), `launchd` about 45 %; in Run 193
  `launchd` used nearly nothing. SpringBoard: "WiFi device not found".
- **Cause, by the samples of what the cores run:** Apple's `IDS` library, not seen in Run 193, together with `libxpc`. It connects to
  `identityservicesd`, which is switched off here, again and again: the loop that Run 138 stopped in SpringBoard.
- Why `wifid` ended each time is not known (a limit of iOS on wake-ups or CPU time is a guess).
- The user noticed no difference in speed. 0 of 14,528 drawing jobs failed; storage healthy.

## Run 195 (booted 24 Dec 10:57:38, KERNEL and SYSTEM): `wifid` without the reconnect loops

- `/usr/lib/libj3wifid.dylib` (new, `tools/iosbin/j3wifid.c`), loaded by `wifid`: skips the connections to `identityservicesd` and `profiled`, as
  `j3probe.c` does in SpringBoard. `wifid` keeps Apple's entitlements; only the load command and the signature differ.
- It writes where `wifid`'s threads are to `/var/log/j3wifid.log`, every 10 s for five minutes: addresses in the code, no names.
- **KERNEL** changes only in the trust list (two new hashes), **SYSTEM** in these two files.
  boot.img sha256 `ea55fa7e55b46c6f72c12f22323d0e5318f3101136cf042932eb28ddc2ef69a3`. All host tests pass.
- **Expected:** requests from iOS in `[J3W]` word 6, `wifid` with one process number and little CPU time.

**Result: the loop is gone, the switch is still grey. `[J3W] 00170017 060cffe5 0f000000 00010000 00000000 00000000 00050000`.**

- **Proven:** `wifid` runs as one process, 1.18 s of CPU in the whole run, and waits in its run loop; `launchd` is quiet again. The skipped connections
  were counted: 1 and 3. The chip and `en0` as in Run 194 (6 networks in one scan). Requests from iOS: still 0.
- **`wifid` takes an interface only if `configd` has it in its list** (`State:/Network/Interface`), and looks again when that list changes (read in its code).
- **`configd` is stuck since the first runs:** state `U` in every `ps` of Runs 193 to 195. An old system report on the phone (August 2016 by its clock) shows
  the place: `gethostuuid()`, in the kernel `IOService::waitForMatchingService` for `IOPlatformUUID`, without a time limit. In that report it is the
  thread that loads `configd`'s parts. An iPhone gets this ID from its NVRAM controller; this phone has none, so nobody publishes it.
- That this is what keeps `en0` out of the list fits everything seen, but only the next run can prove it.

## Run 196 (booted 24 Dec 11:10:42, KERNEL only): the device ID that `configd` waits for

- `hostid.h` (new): an ID made from the storage chip's number, always the same on one phone; the number cannot be read back from it, and neither is logged.
- The kernel sets and publishes it as `IOPlatformUUID`, with the calls of `IOPlatformExpert::registerNVRAMController`, soon after the display starts.
- **This lets `configd` finish starting for the first time**, with everything it does for the network, so the start of iOS itself can change.
- **Only KERNEL changes.** boot.img sha256 `58ecd1382e747c7a7934b95d6fbe1a236d15bb2b04739a5cb374045bbf1cadda`. All host tests pass.
- **Expected:** `configd` in state `S`, `[J3W]` word 3 begins with `1f`, requests from iOS.

**Result: Settings > Wi-Fi shows the networks. Last `[J3W] 00170017 0685ffe6 1f000000 001d001c 00000000 02070090 00750000`.**

- **Seen by the user:** the list is there and comes back after switching Wi-Fi off and on; start time and feel as before; no Wi-Fi address in About.
- **Proven:** `configd` is in state `S` for the first time. `wifid` sent 519 requests; 28 of 29 scans were asked for by iOS and 144 network records
  handed over, without a fault or controller error. So the missing device ID was the blocker. Part 5a works.
- **New problem:** from the time the Wi-Fi page was opened, Settings (`Preferences`) used a whole core, 236 s in total, and `launchd` 28.5 s instead of 5.9 s.
  Guess: `MCProfileConnection`, which that page uses, reconnects to the switched-off `profiled` without a pause, as in SpringBoard (Run 137) and
  `wifid` (Run 194). There are no samples of Settings from this run.
- Graphics: 40,168 jobs, 0 failed. Storage: no errors.

## Run 197 (booted 24 Dec 11:25:48, KERNEL and SYSTEM): About shows address, model and serial number; Settings without the loop

- Read in `libMobileGestalt`: the Wi-Fi address is `local-mac-address` of a network controller's parent called `wlan` (or `sdio`); the model is
  `model-number` and the serial number `IOPlatformSerialNumber` of `IOPlatformExpertDevice`. None of the three was in iOS's saved answers on the phone.
- `wifi_net.h`: a new object `wlan` with the address, between the display service and our controller; the model number (`SM-J320FN`) together with the device ID.
  Only what About shows changes: iOS itself still sees an iPhone4,1.
- The serial number was read once from `efs` (mounted read-only). It is in the git-ignored `fw/wifi/serial.txt` and in `/usr/share/j3wifi.bin` on SYSTEM,
  behind the Wi-Fi address; not in the kernel image, the log or this repository.
- Settings loads `libj3wifid.dylib` as `wifid` does (entitlements unchanged) and skips those connections. It writes where its threads are to
  `/var/mobile/Library/Logs/j3settings.log`, in case the loop is something else.
- SYSTEM: three files changed. boot.img sha256 `64ec88ebd5b678b05c5c8cf480797406fa68d33c64fce7a789c4b3423eac7700`. All host tests pass.
- **Expected:** the three lines in About; `Preferences` and `launchd` quiet with the Wi-Fi page open.

**Result: the serial number shows, Settings is quiet; Wi-Fi address and model still empty. Last `[J3W] 00170017 0849ffdb 1f000000 00030002 00000000 00b40014 000d0000`.**

- **Seen by the user:** serial number there, no Wi-Fi address, no model; everything smooth and normal.
- **Proven:** the loop in Settings was `MCProfileConnection`: one connection skipped, and `Preferences` used 6.0 s of CPU instead of 236 s, `launchd` 6.8 s
  instead of 28.5 s. 180 requests from iOS, no fault. Graphics: 40,002 jobs, 0 failed. Storage: no errors.
- **Model, correction:** the line above that none of the three was in iOS's saved answers is wrong for the model; the wrong key was looked up. Run 196's
  `/var/mobile/Library/Caches/com.apple.MobileGestalt.plist` holds an empty `ModelNumber`, saved before the kernel had one.
- **Wi-Fi address (read in the code):** About does not ask `libMobileGestalt`. `-[AboutDataSource _macAddress]` takes the first `IEEE80211` interface of
  `SCNetworkInterfaceCopyAll`, and that gets `IOMACAddress` from the *controller's* properties. Ours was only on the interface object.

## Run 198 (booted 24 Dec 12:03:22, KERNEL and SYSTEM): Settings > About is complete

- `wifi_net.h`: `IOMACAddress` on our controller as well. The `wlan` object is now registered, so that a search by name finds it.
- `libj3probe.dylib`: removes the file with the saved answers once, when SpringBoard starts (marker `/var/mobile/Library/Caches/j3-model-cleared`); iOS writes a new one.
- SYSTEM: one file changed. boot.img sha256 `57a5b7e5b7667d014613626ff9aafaf6ff39ede63989dcf36a46da8c250c406a`. All host tests pass.
- **Expected:** Wi-Fi address and model in About.
- **Result (user):** About shows Wi-Fi address, model and serial number; the network list still appears; the phone runs as in the last run.
- **Proven (log, var201):** iOS's saved device answers were removed once and written again. 4 scans of 4 asked for, 11 networks in the last one, 198 requests from iOS, no driver error. Settings was started three times and used 1.1, 3.4 and 2.8 s of CPU. 51,657 GPU jobs, 0 failed. Storage: 0 errors.

## Run 199 (booted 24 Dec 12:13:16, KERNEL only): iOS gives up before it asks our driver to join

- `wcn_join.h` (new): reads iOS's join request (20), finds the network in the list of the last scan, and makes the ten commands that Samsung's driver sends (WPA2, open login, AES, group cipher, password login, empty key, channel, address, name). Only WPA2 with a password and AES is accepted.
- `wifi.c`: the driver's thread sends them, waits for each answer, then for the chip's "joined" report and for the router's first login message (first of four). It sends one frame of our own ("please begin the login"), the first data to leave the phone, and disconnects.
- **iOS will still say that it cannot join:** the key exchange is Run 200. The password's key, which iOS sends along, is not read yet.
- `wcn_msg.h`: reads the chip's joined / thrown out reports and received data. Everything except login messages is still dropped.
- Checked in `wifid`'s code: request 20 with 464 bytes, security flags at 8 and the network's address at 48. **Still a guess:** the name at 12/16 and the key length at 60 (from m0xnu), and the whole exchange with the chip.
- `[J3W]` word 5 after a join: step << 24, detail << 8, login messages << 4, then bits: 1 first login message seen, 2 our frame sent, 4 the chip's cipher list kept, 8 thrown out by the network. Steps: 02 to 06 refused by us (name, security, key length, not in the list, no AES), 10 + command = no answer, 30 no result, 31 refused by the network, 32 joined without a login message, 40 login message seen, 41 another one after our frame. No name, address or key is logged.
- Host tests: request, choice of network, all commands, a data frame, the reports, and 40,000 damaged reports, with the address and undefined-behaviour checks. boot.img sha256 `615db4419ca91aa43f90c5be21b2b1ce05e665007b992cb3cf4eff9892023db9`. SYSTEM is unchanged.
- **Expected:** 40 or 41 in word 5.
- **Result (user):** "Unable to join" very quickly after the password was entered.
- **Proven (log, var202):** no join step in word 5 and no unknown request: iOS's join request never reached our driver, so **the new join code has not run yet**. 2 scans, no driver error; 17,008 GPU jobs, 0 failed; storage: 0 errors.
- iOS wrote its Wi-Fi settings file at 12:20, but the keychain database still has its dates from August 2016. `wifid` saves a new password there (`SecItemAdd`) before it joins.
- Checked in `wifid`'s code: name length at 12, key at 72, key length 32 at 60, flag 8 for WPA2 with a password, and the ability bits that we report allow WPA2. These are no longer guesses.
- **Still a guess:** that the join stops because the password cannot be saved or read back. The error code is not logged anywhere yet. The keychain did accept a key in Run 90.

## Run 200 (booted 24 Dec 12:31:32, KERNEL and SYSTEM): the keychain works; iOS finds no login type that it knows

- How iOS passes the password on (read from its code): Settings saves it in the keychain (`SecItemAdd` in the MobileWiFi library), `wifid` reads it from there. Both programs still have Apple's permissions for the keychain, so our signing is not the cause.
- `wifipass.h` (new, in `libj3wifid.dylib`): the calls to the keychain in `wifid` and MobileWiFi go through our library. The real keychain is always asked first. Settings also hands the password to `wifid` over a local socket (`/var/run/j3wifi.sock`, only for the user `mobile` and root), and `wifid` uses it when the keychain gives nothing. It stays in memory only: after a restart it has to be typed again.
- "Locked" is answered as "no passcode": with "locked" iOS does not read any Wi-Fi password before the first unlocking, and this port has no passcode.
- New in `/var/log/j3wifid.log` and `j3settings.log`: `keychain` call (1 add, 2 update, 3 read, 4 delete), its result, 1 = answered from memory; `lock state`; `driver` request, length, result, error; `says` = `wifid`'s own error texts with numbers. Names of networks are shown as `@`. Passwords, their lengths and names are never written.
- Tests: the password store, 200,000 damaged messages, the log texts, and the redirection on Apple's own `wifid` and MobileWiFi (on the Mac): all four keychain calls and the lock check are led to us. All host tests pass.
- SYSTEM: one file changed. KERNEL: only the new fingerprint of the library; the join code is that of Run 199. boot.img sha256 `cc8cdaad050599441c79293562ec8a96957d3c4de4cbe6566d5389fb5b3715c5`.
- **Expected:** still "unable to join" (the key exchange is not there yet), but after a few seconds, with step 40 or 41 in word 5 of `[J3W]`.
- **Result (user):** "Unable to join" as quickly as in Run 199.
- **Proven (log, var203):** the password was saved and read back (`keychain` results 0; "not found", -25300, before it was saved), so **the guess of Run 199 was wrong**. The answers from memory were never needed. "Lock state" is 3, no passcode, without our help.
- **Proven:** both tries ended in `wifid` with "Failed to associate: -3900", before any join request (20) to our driver. 7 scans, 13 networks in the last one, no driver error; 23,163 GPU jobs, 0 failed; storage: 0 errors.
- Read from `wifid`'s code: after reading the password it goes through the login types that the network offers (`IE_KEY_RSN_AUTHSELS`) and takes only 1 (WPA2 with a server) and 2 (WPA2 with a password), and 3 to 6 only under conditions. If nothing is left, the result is -3900.
- The test network was a phone's hotspot set to "WPA2/WPA3 Personal" (user). **Cause, read from the code:** when `wifid` prepares the request, it takes the offered type with the highest number (`0xa1240`), also one above 6 that it does not know. With WPA3 that is 8, and the result is -3900. Confirmed by Run 201: with only the known types shown, iOS asks our driver to join.

## Run 201 (booted 24 Dec 12:41:47, KERNEL only): the phone connects to a network and gets its first login message

- `wcn_ap.h`, `wcn_known_logins()`: if a network offers WPA2 (types 1 or 2), all other login types are left out of the copy that iOS gets. Networks without WPA2 stay as they are, and iOS refuses them. The driver keeps the original.
- Tests: a mixed WPA2/WPA3 network, WPA2 alone, only new types, and 200,000 damaged ones with the address checks. All host tests pass.
- SYSTEM is unchanged (Run 200). The keychain works, so the password memory in `libj3wifid.dylib` can go in a later build. boot.img sha256 `5c66af639a24d7047a17ca308ffb3258bcb3ce7ca2e4db79da196a31396e2b83`.
- **Expected:** a join request (20) reaches the driver, step 40 or 41 in word 5 of `[J3W]`, and "unable to join" after a few seconds, because the key exchange is not there yet.
- **Result (user):** joining a phone's hotspot (WPA2/WPA3) stayed on "joining"; after leaving and opening Settings again: "unable to scan", empty list. The hotspot showed no connected device.
- **Proven (log, var204):** `[J3W]` word 5 = `41000027`: the network accepted us, its first login message arrived (two in all), our own frame was sent, and another login message came after it. All ten commands were answered without an error code. So connecting, receiving and sending work.
- Three requests to join (20) came. The first two ended in iOS as planned ("Failed to join", -3905). The third never ended: `wifid` waited idle for the message "joining is over" (9). Its code has no time limit for that (its timer is set ten years ahead), and scans wait behind it, hence "unable to scan".
- The driver's thread was alive after that (it kept updating its words), without an error. **Still a guess:** whether the third message was lost on the way or the third join never ran; joins are not counted yet, and the result of sending the message was not looked at.
- 0 failed transfers to the Wi-Fi chip; 29,910 GPU jobs, 0 failed; storage: 0 errors.
- **Next:** repeat the message until `wifid` has fetched the result, count the joins, and do the key exchange.

## Run 202 (booted 24 Dec 13:01:44, KERNEL only): connected to a WPA2 network

- **Key exchange** (`wcn_key.h`, after m0xnu's `wifi_process_eapol`; `wifi_wpa.h` unchanged from there): the driver answers the network's first login message, checks the third one (signature, counter, the network's cipher list against the one from the scan), answers it and gives the chip both keys. A new group key later on is taken too. A repeated third message is answered, but the same keys are never installed twice.
- **iOS is told:** joined (result 1; events 9, 3, 4 and "link on"); the current network, its address, channel, signal and state are answered. When the network or iOS ends the connection: event 4 and "link off".
- **Hang of Run 201:** "joining is over" and "scan done" are repeated once a second, at most 20 times, until iOS has fetched the result. A request that arrives during a join is no longer lost, and leaving is now really passed on to the chip.
- The key from iOS is wiped from the request as soon as the driver has it, and all keys when the connection ends. Nothing of it is logged.
- `[J3W]` word 5: step 0x50 = connected; 0x40 = no third message (wrong password), 0x41 to 0x47 see `join()` in `wifi.c`. Word 4: scans, scans asked, joins, joins asked, results told again, new group keys, telling failed.
- **Checked on the Mac:** a whole login with invented values computed by Python and openssl (`tests/make_key_vec.py`): our answers are identical byte for byte; every single wrong bit in the third message is refused; damaged messages never read or write outside.
- **Guesses:** how the chip wants the keys (from Samsung's driver, never tried here), and that the events are enough for the tick in Settings.
- iOS's own data does not go through yet, so no internet with this build.
- **Result (user):** the hotspot lists the phone as connected and it stays connected; Settings keeps showing the wheel, no tick. Wi-Fi off: the hotspot drops the phone; on again and joining a second time works. A wrong password gives "incorrect password". No hang.
- **Proven (log, var205):** `[J3W]` word 5 = `50000027`: whole key exchange done, both keys taken by the chip without an error code, 2 login messages. The connection was there in samples 278 s to 374 s; then `52` (ended by iOS). 0 failed transfers.
- Five joins up to 406 s. The first two ended after our first answer with reason 196 and "Failed to join" (-3905). Settings had stored a new password for each and deleted it again; the third one worked. So most likely those two passwords were typed wrong; 196 is not an official reason, so it seems to be the chip's own number (guess).
- **Found:** at least one message to iOS after joining was not delivered (word 4, last bit). `kev_post_msg` returns an error only when there is no memory buffer at that moment or the message is too long, and ours are short. Which of the three it was is not logged. If it was "link on", `configd` never began to ask for an IP address.
- **Not proven:** that the wheel is only the missing address; it is expected, since iOS's own data is still dropped.
- 33,597 GPU jobs, 0 failed; storage: file system check without errors.
- **Next (5c):** repeat undelivered messages, pass iOS's data to and from the chip, then an IP address.

## Run 203 (booted 24 Dec 13:34:31, KERNEL only): iOS has an IP address, Settings does not show it

- **Found first (var205):** iOS's network settings have a Wi-Fi service for `en0` with DHCP, so nothing is missing there. `configd` starts asking for an address when it hears "link on".
- **Sending:** `en0`'s output function puts frames into 32 places, the driver's thread sends them, also during a scan. Messages longer than 1024 bytes are filled up to 2048 bytes, as in Samsung's driver.
- **Receiving:** every frame that is not a login frame goes to iOS as a packet, IP head at a whole word. Our own broadcasts that come back are dropped. Both directions are shown to iOS's packet filter, which DHCP and ARP use.
- **Messages to iOS** ("joined", "link on" and so on) are tried again up to 25 times, 20 ms apart, when the kernel has no buffer for them.
- `[J3W]` once connected: word 2 = frames sent << 16 | received. Word 5 with step 0x50: frames lost << 16 | what was seen << 8: 1 asked for an address, 2 answer, 4 ARP answer, 8 name answer, 0x10 TCP, 0x20 new group key, 0x40 a message to iOS was lost. Word 4, last 4 bits: last message that needed another try. No addresses, names or contents.
- **Checked on the Mac:** frames of 14 to 1514 bytes come out unchanged in both directions at any offset; the kernel's packet functions were read in the disassembly (a packet that is refused is freed by the kernel, not by us).
- **Expected:** an IP address and the tick. **Not expected yet:** web pages, because `mDNSResponder` (names) and `networkd` are still switched off.
- **Result (user):** connected, but the wheel stays and Settings shows no IP address. The hotspot lists the phone with an IP address.
- **Proven (var206): iOS got an IP address.** It saved a lease from the hotspot for `en0`: one hour, with router, name server and the router's hardware address. `[J3W]`: asked for an address, answer came, ARP answer came; 21 frames sent, 5 received, 0 lost, 0 failed transfers; no message to iOS needed another try. Connected at every sample from 214 s to 342 s.
- **Proven:** no TCP and no answer to a name question was seen. After the address, no more frames went in either direction.
- **Read in the code:** Settings shows the wheel when it is "joined but no IP" for itself. `configd` contains the check for login pages (`CaptiveNetworkSupport`): it fetches `http://captive.apple.com/hotspot-detect.html` and sets the rank of the connection.
- **Very likely, not proven:** that check hangs because it needs names, and `mDNSResponder` is switched off. Until it is over, the connection is held back from the rest of iOS, and so from Settings.
- 27,383 GPU jobs, 0 failed; storage: file system check without errors.
- **Next:** switch on `mDNSResponder`, its helper, `networkd` and `networkd_privileged`. `/private/var/networkd` has to belong to user 24 (`_networkd`); our start program gives it to root.

## Run 204 (booted 24 Dec 13:50:24, KERNEL and SYSTEM): internet over Wi-Fi

- **SYSTEM:** the start files of `mDNSResponder`, `mDNSResponderHelper`, `networkd` and `networkd_privileged` lose their `.disabled`. All four are Apple's own, unchanged.
- **Start program:** `/private/var/networkd` now belongs to user 24 (`_networkd`), as in Apple's image; it was given to root. New code hash in the kernel, the old one stays in for going back.
- **KERNEL:** only the hash list changed; the drivers are those of Run 203.
- **Checked on the Mac:** the old and the new system image differ in these four names and the start program, nothing else; all host tests pass.
- **What the log will show:** `[J3W]` word 5: 8 = answer to a name question, 0x10 = TCP. The process list shows whether the four services stay alive.
- **Guess to be tested:** Settings shows the tick and the address once the check for login pages can look up names.
- **Result (user):** Lock Screen as quickly as usual (13:51). The Wi-Fi symbol is in the status bar. **Weather shows temperatures and Stocks shows prices.** Still no tick and no IP address in Settings. Maps has no tiles, Weather finds no other cities. Safari stays black.
- **Proven (var207): internet.** `[J3W]` word 5 = `50001f27`: address, ARP, **answers to name questions and TCP data** came in, 0 frames lost, 0 failed transfers. While Weather was open 26 more frames were sent and 25 received, with Stocks 74 and 59; 195 and 139 in all, connected to the end of the log (599 s).
- **Proven:** `mDNSResponder`, `networkd` and `networkd_privileged` ran the whole time with the same process numbers.
- **My guess from Run 203 was wrong or only half of it:** names work now, but Settings still shows the wheel. Read in the code: Settings looks up the Wi-Fi service in iOS's network settings and then this service's `IPv4` entry in `configd`'s state. **Cause found in the code, not yet tested on the phone:** for the first step Settings locks the network settings through the helper `SCHelper` (`SCPreferencesCreateWithAuthorization` always uses `UseEntitlement` on iOS 9). Our system image has `com.apple.SCHelper-embedded.plist` switched off, so the lock fails twice, Settings never watches the address and shows neither address nor tick. Settings' own permission for this is still in its signature.
- **Safari:** started twice, used 0.3 to 0.8 s of processor time and then waited for something; no web page process (`WebContent`) was ever started. So it is not a network fault. The same may be true for Notes (guess).
- **Maps and the city search (guess):** both use `geod`, which is still switched off.
- 73,708 GPU jobs, 0 failed; storage: file system check without errors.
- **Also switched off, possible causes for Safari and Notes (guess):** `accountsd` and Safari's `webbookmarksd`. The web page engine itself (`com.apple.WebKit.*.xpc`) is in the image.
- **Next (Run 205):** switch on `SCHelper`, `geod`, `accountsd` and `webbookmarksd`; log what Safari waits for if it stays black.

## Run 205 (booted 24 Dec 14:12:23, KERNEL and SYSTEM): Safari opens web pages, Settings shows tick and address

- **SYSTEM:** `SCHelper` (Settings reads the network settings through it), `geod` (map data), `accountsd` and Safari's `webbookmarksd` are switched on. All four are Apple's own, unchanged. The start program no longer lists `geod` as switched off.
- **Safari and Notes** now load `libj3wifid.dylib` like Settings does. In these two it stops the endless connecting to `profiled` and `identityservicesd`, waits at most 2 s for `accountsd` instead of for ever, and writes to `Library/Logs/j3app.log` in the app's own folder where the threads are (addresses only). It does not touch passwords there.
- **KERNEL:** only the hash list changed (28 hashes).
- **Checked on the Mac:** the old and the new system image differ in the four names, Safari, Notes, the library and the start program, nothing else; `wifid` and Settings come out as before; all host tests pass.
- **What the log will show:** `hook accounts`, then in each `time` line how often the app waited for `accountsd` and how often the limit ended the wait.
- **Guesses to be tested:** the tick and the address appear in Settings; Safari and Notes get past the black screen; Maps shows tiles and Weather finds cities.
- **Risk:** `accountsd` depends on services that are still off and may restart again and again.
- **Result (user):** after about 30 s an Apple logo with a progress bar, which moved and gave way to the Lock Screen. **Tick and IP address appear in Settings. Safari opens and shows a web page.** The connection is lost soon, for example after a search. Notes, map tiles and the city search were not reported.
- **Proven: `SCHelper` was the reason for the missing tick.** It runs when Settings opens the Wi-Fi page.
- **Progress bar:** `datamigrator` was started at the same time as `accountsd` and used 32 s of processor time, then ended. In its code `accountsd` asks for this when it finds no note that the accounts were migrated. Whether it comes again at the next start is open.
- **Safari (var208):** starts `WebKit.Networking` and `WebContent`. It waited for `accountsd` 8 times and the time limit was never needed, so `accountsd` answers. That its absence kept Safari black in Run 204 fits, but was not tested alone.
- **`accountsd` is too busy:** 302 s of processor time in about 7 minutes, most of one core. **Guess:** the same endless connecting to switched-off services as in `wifid` (Run 194).
- **Connection lost (proven):** three times seen in the log, each time reported by the chip (step 0x51), reasons 199, 199 and 193; our driver had no transfer error and connected again each time. 1,637 frames sent, 1,739 received. Before two of the losses 29 and 73 frames had been dropped.
- **What the reasons mean:** in the chip's firmware (0x3c10e to 0x3c152) both come from the same place: a counter is above its limit, then the connection is given up. The reference driver calls 193 "AP leaving". Very likely it is the count of missed beacons, so the chip no longer hears the network.
- **Likely cause (guess):** our driver sends up to 8 frames in a row and waits up to 0.6 s for each when the chip has no free channel, without reading what the chip has received. The reference driver reads before every single frame and never waits there. With much data both sides then wait for each other, the chip's memory fills up and it hears no beacons. The 32 places for waiting frames also fill up, which are the dropped frames. A search for networks while connected could play a part as well.
- 69,819 GPU jobs, 0 failed; storage: file system check without errors.
- **Next (Run 206):** never wait for a free channel, read before each frame, more places for waiting frames; log the longest wait and whether a search ran before a loss; `accountsd` loads `libj3wifid.dylib`.

## Run 206 (booted 24 Dec 14:33:18, KERNEL and SYSTEM): Wi-Fi stays connected, Notes opens

- **Sending (`wifi.c`):** iOS's frames never wait for a free channel any more; a frame that finds none stays in the queue, and the driver goes on reading. After each frame it looks whether the chip has data. A frame that finds no channel for 2 s is dropped. Before: 0.6 s of waiting for each frame, up to 8 in a row, without reading.
- **Commands and login frames** still wait for a channel, now up to 3 s, but read meanwhile.
- **Queue:** 128 places instead of 32.
- **`accountsd`** loads `libj3wifid.dylib`: no endless connecting to `profiled` and `identityservicesd`, and a log of where its threads are (`j3accountsd.log`, addresses only).
- **What the log will show:** `[J3W]` last word 15:0 = longest time without a free channel since the last join in ms; the reason behind step 0x51 has bit 15 set when a search for networks ran in the 10 to 15 s before.
- **Checked on the Mac:** all host tests pass, but they do not cover this part of the driver; it can only be tested on the phone. The old and the new system image differ in `accountsd` and the library, nothing else.
- **Guesses to be tested:** the connection lasts while a search page loads; `accountsd` becomes quiet; the progress bar does not come again.
- **Result (user):** Wi-Fi does not drop any more, Safari works, Weather finds more cities, the Wi-Fi symbol shows different strengths, the phone feels normal. Notes opens; it crashes when the iCloud sign-in comes up and works after a restart, which skips that. No map tiles.
- **Proven (var209):** connected to the end of the log (at least 190 s), 3,960 frames sent and 4,038 received, 0 lost, no transfer error; a new group key in between was taken. iOS asked twice to join, no loss was recorded.
- **Which change cured it is open:** the longest time without a free channel was 0 ms, so the waiting that I blamed never came up in this run. Reading between frames may prevent it, or the quiet `accountsd` helped; both were changed at once.
- **`accountsd` is quiet:** 3 s of processor time instead of 302 s. `datamigrator` only ran for a moment (0.07 s).
- **Notes:** the first start ended with "crash" about 1 to 5 s after its start-up page was answered. The reason is not logged.
- **Map tiles are downloaded, but not drawn.** Over 3,000 frames each way while Maps was open; the tile store holds 10 pictures. In iOS's map library (`VectorKit`) 73 shaders begin with `#extension GL_EXT_shader_framebuffer_fetch : require` and 72 with `GL_APPLE_clip_distance : require`. Our Mesa driver offers neither, so it has to refuse them. That this is the only reason is very likely, not proven: refused shaders are not logged yet.
- **The chip can do it:** the Mali-400's shader code has an instruction for reading the picture (`fb_color` in Mesa's own description of it); Mesa's Lima driver does not use it yet.
- 83,958 GPU jobs, 0 failed; storage: file system check without errors.
- **Next (Run 207):** make these shaders usable, log refused shaders; log why Notes crashes.

## Run 207 (booted 24 Dec 15:02:10, KERNEL and SYSTEM): Maps shows its map

**Result: Maps draws streets with the right colours.** It moves smoothly and without flicker. New tiles take a while to load.
Everything else behaves as before. Both partitions were read back after writing and matched.

Proven:

- The chip can read the picture: all three checks in the cube app are right (over a clear, over an earlier picture, twice in one go),
  with red, green and blue in the right order. Mesa's notes on this instruction are correct.
- Not one shader or program was refused in Maps, and one that reads the picture was in use. 45,109 GPU jobs, 0 failed.
- Tiles are saved: 47 in the map database, 10 before. During this visit to Maps at least 37 tiles (about 0.33 MB) came in over 32 s.
- `geod`, Apple's tile downloader, used 10.8 s of processor time, Maps itself 7.9 s.
- Wi-Fi stayed connected: 6,106 packets sent, 6,541 received. **42 were lost in our driver** (none in Run 206), and for up to 119 ms
  the chip had no free channel.

Not proven, still a guess:

- Before this run the shaders were refused. It fits, but was never logged.
- Why new tiles are slow. Candidates: the lost packets (each makes the other side wait and send again), `geod`'s own work, slow
  storage. The counter does not tell sending from receiving; the likeliest place is the full sending queue (128 packets) while the
  chip has no free channel. There were also far more packets than the saved tiles explain; their sizes are not logged.
- Why Notes crashed in Run 206: the iCloud page did not come up this time, so nothing ended. The crash log was in place.

Found before building:

- Maps' drawing library (VectorKit) has 73 pixel shaders and 72 vertex shaders. Every pixel shader demands
  `GL_EXT_shader_framebuffer_fetch` (reading what is already drawn), every vertex shader `GL_APPLE_clip_distance`. Our driver had
  neither, so it must have refused all of them. That this is why no map tile is drawn is very likely, but not logged so far.
- Only 23 pixel shaders really read the picture, and one vertex shader (the globe) uses the clip distance.

Changed:

- **Graphics driver, compiler (Mesa Lima):** a new instruction loads the pixel's present colour from the tile buffer. The
  instruction format was already in Mesa's notes for this chip, but Mesa never used it: whether the chip does what the
  notes say is the main open question. A shader that reads the picture no longer lets the chip skip what is behind it.
- **Graphics driver, iOS side:** the clip distance line becomes a comment and `gl_ClipDistance` an ordinary varying, so the
  globe is drawn without being cut. Refused shaders and programs are written to the app's `Library/Logs/j3gl.log`.
- The new ability is **not announced** to iOS. QuartzCore would otherwise change how it blends everywhere. Maps does not ask first.
- **Cube app (Tips):** checks reading the picture three times at its start and shows `read N of 3` below the cube.
- **Safari and Notes:** `libj3wifid.dylib` writes the name and reason of an uncaught exception, or the signal, with addresses.

Checks on the Mac, with the driver's own compiler built for the Mac:

- All 73 pixel shaders compile; exactly the 23 that need it read the picture, once each.
- 72 of 74 tested pairs of Apple's vertex and pixel shaders compile. One vertex shader reads a texture, which this chip cannot do in
  a vertex shader; the other failure is a variant with every option on at once, which needs too many textures.
- The system image differs from Run 206 in three files only. 30 hashes, all host tests pass.
- KERNEL sha256 `74d5f30a6d62d85b9477e3592394bf1569fd03fe960f080950f47edb446bbe36`, SYSTEM sha256
  `ebf2fa28385b05a36cb36e80056ef1fcbe20b0ecb811678aec45ec0bfd63314b`.

## Run 208 (flashed 24 Dec, KERNEL and SYSTEM, started 15:39:26; the screen froze in Maps): fewer lost Wi-Fi packets, and what slow map tiles wait for

- **Likely cause of the 42 lost packets (from reading the code, not measured):** one block from the chip can bring many packets, and
  iOS answers about every second one. The driver sent only one waiting packet for each block it read, so the queue could fill up.
- **Driver:** with 8 or more packets waiting it now sends up to 8 in a row, also while the chip has data. The queue holds 256
  packets instead of 128. When it is full, iOS waits up to 20 ms before a packet is thrown away. A received packet for which there
  is no memory gets three more tries.
- **Counters** (commpage + `0xca0`, numbers only): bytes, packets lost by cause, longest queue, packets in a block, small packets, time
  spent reading and sending.
- **`geod`**, which fetches the tiles, loads `libj3wifid.dylib`: every second for three minutes where its busy threads are, with the
  Wi-Fi and storage counters, in `Library/Caches/GeoServices/j3geod.log`. Addresses and numbers only, no places.
- The system image differs from Run 207 in two files. 31 hashes, all host tests pass. There is no host test for the waiting itself.
- KERNEL sha256 `b45df4f30e75888fc1b28dcbcd0f88a40556f89d9c3203e60d3247fcde3d4f14`, SYSTEM sha256
  `a189db89f01ec49dce639c1e1db5790f05dd93d65d8c443d1c5b1d88bbc1cdcb`.

**Result (pull 211).** The phone started normally and Wi-Fi connected. In a new city Maps showed only its grid. When a place was opened, the
whole screen stood still, with the Wi-Fi symbol still there. Restarting to TWRP with the buttons worked.

Proven:

- **The graphics chip hung, not the phone.** The first failed job was between 375 and 407 s after the start, by the taps at about 402 s.
  Until then: about 39,000 jobs without a failure. After it every pixel job failed (2,375), with error `0x40`: pixel core 0 did not take
  its reset. The driver knew no stronger way, so no picture could be drawn again. iOS itself, touch and Wi-Fi went on.
- **No packet was lost** (Run 207: 42). The queue reached 108 places, close to the old limit of 128, and iOS never had to wait for a
  place, so the new waiting did not cause the freeze.
- **While the grid stood there, nothing was being fetched:** for almost two minutes hardly any data came, there were no taps, and `geod` was
  idle. So neither Wi-Fi nor storage was holding tiles back at that time.
- **A mistake in Run 208:** the new counters shared their place (commpage `0xca0`) with the record of what the cores do (`0xbc0` to `0xcdf`).
  Both wrote numbers there, so some lines were garbled. The figures above are from the lines that fit together.

Still a guess:

- What made the core hang. The new picture for the place page (720 x 280) appeared just before. The first error was overwritten by the later ones.
- Whether Run 208 has anything to do with it: no place was opened in Run 207.
- Why Maps did not ask for more tiles.

## Run 209 (flashed 24 Dec, KERNEL and SYSTEM, started 15:56:30; no freeze, no streets): the graphics chip restarts after a hang

- When a core does not take its reset, the driver restarts the whole chip between two jobs: first with its reset line, and if that does not
  help by switching it off and on, then page tables, cache and cores as at the start.
- A core is now also reset when its bus does not stop first.
- The log keeps the **first** error with its status, page table state and fault address, and counts the restarts.
- The record of the cores has 48 places instead of 64, so it no longer overlaps the Wi-Fi counters (kernel and `libj3probe.dylib`).
- Not fixed: what makes the core hang, and the tiles that Maps does not ask for.
- The system image differs from Run 208 in one file. 31 hashes, all host tests pass; the chip restart has no host test.
- KERNEL sha256 `1d77eba2b1e438a3eb7ca38bd1827a1357dfeaed6ad592af419a9808e99b4c4a`, SYSTEM sha256
  `eda996b51fad8520afa93e249135fa030ec1ac6a398caad5f71559bb94c0d594`.

**Result (pull 212).** Opening a place no longer froze the screen. Maps showed no streets, neither in a new city nor where it first opened.

Proven:

- **The graphics chip failed again at the same point, and the screen went on.** Three jobs of Maps failed (counted once for each core, so 6),
  right after Maps had made its small view for the place page (720 x 280). The cores took their reset this time; the restart of the whole
  chip was not needed and is still untested.
- **The first error:** both cores reported a write to an address they may not use, then waited until the time limit.
- **After three failed jobs our driver gives an app no more graphics time**, so Maps' pictures stood still from then on.
- Later Maps' 56 MB of graphics memory were full and three requests were refused. This came after the failures.
- **No streets were drawn although tiles were saved.** The street shader that reads the picture was used in Run 207, not in Runs 208 and 209.
- The satellite pictures Maps fetched in both runs came when a place was opened.
- Again no Wi-Fi packet was lost.

Corrected: the driver read the faulty address from the wrong register (`0x10` instead of `0x0c`), which always gives 0. The "fault address"
in all logs up to Run 209 means nothing. None of the 145 Maps shaders that compile on the Mac needs scratch memory, so that is not the cause either.

Still a guess: that the changed `geod` of Run 208 keeps the streets away. Between Run 207 and Run 208 only `geod`, `libj3wifid.dylib` and the
Wi-Fi driver changed.

## Run 210 (flashed 24 Dec, KERNEL and SYSTEM, started 16:12:15; some tiles, many empty): Apple's own `geod` again, and where the chip wants to write

- `geod` is Apple's file again, byte for byte. If the streets come back, the change of Run 208 was the cause. The Wi-Fi changes stay.
  Its old log `j3geod.log` is still in the `GeoServices` folder on the phone.
- The faulty address comes from the right register. A core that reports a forbidden address is stopped at once (error `0xc0`), not after 0.5 s.
- The app's log lists all outputs of a failed job, their size and the memory they belong to.
- Not fixed: the forbidden write itself.
- The system image differs from Run 209 in two files. 30 hashes, all host tests pass.
- KERNEL sha256 `681831b8d47557c3f8acb1b29c7f49ab5ea640abb72274a8eaad3b4a64038f73`, SYSTEM sha256
  `56035c044881c623d139e700062bd40b3b30e7ef47becd8fefca906424198bfd`.

**Result (pull 213).** Still no streets in cities. Zooming out brought one tile with roads. With the whole world in view three quarters were
drawn, with borders and names; the north-eastern quarter stayed an empty grid. Switching to Satellite ended Maps. The screen never froze.

Proven:

- **The changed `geod` was not the cause:** Apple's own file was back and the streets were still missing.
- **For the world view three base tiles were saved, the largest with 106 KB; the fourth is not on the phone.** No base tile was saved for the cities.
- **Apple's GeoServices refuses a map tile of more than 512,000 bytes** ("too big to parse", check at `0x2640ea0e` in the shared cache).
- **Where the chip wrote:** `0x46cd3c40`, in the part of the memory for apps' finished pictures: `0xd3c40` bytes, about 301 lines, into a picture.
- The restart of the whole chip was not needed. Maps ended by itself ("crash") when switching to Satellite; why is not in the log.

Still a guess:

- That the missing tiles are over that limit. It fits (the empty quarter has by far the most borders and names; Run 209 loaded much more than it
  saved), but no log has shown their size yet. Then Run 207 only looked right because a place with smaller tiles was in view.
- That the write past the end comes from blocks: the chip writes 16 lines at a time, and our driver only gave it the picture's own lines. 1280
  is a multiple of 16, the heights of the place page (280 to 364) mostly are not.

## Run 211 (flashed 24 Dec, KERNEL and SYSTEM, started 16:35:48; place pages work, tiles still empty): large map tiles, and pictures whose height is not a multiple of 16

- **Map tiles up to 4 MB:** `libj3wifid.dylib` is now loaded by Maps and `geod` and takes the same steps as Apple's code for tiles over the
  limit. Its log has only their sizes and number, not which tiles.
- **Graphics:** an app's picture is only shared with the chip if whole blocks of 16 lines fit into its memory, otherwise it is copied. The kernel
  refuses a job that would write past the end; `tests/mali_test.c` checks this.
- Maps now writes why it ends, as Safari and Notes do since Run 207.
- The system image differs from Run 210 in four files. 32 hashes, all host tests pass; the tile part has no host test.
- KERNEL sha256 `7b5b7c5874a8928a523391bb4057996f4f73c723a1dfbaa751046c37426f28b1`, SYSTEM sha256
  `f3b21e3a41a6d3924a91a8ae78fb2fbb202cb31eadf95b52b849797f41b2a9cd`.

**Result (pull 214).** The place page opened with a satellite picture behind the name. The world view had the same empty quarter, the city no
streets, and switching to Satellite still ended Maps.

Proven:

- **Place pages work:** 71,075 graphics jobs, none failed. So the write past the end did come from blocks of 16 lines.
- **The part for large tiles never ran.** It looked for `initWithVMP4:localizationData:tileKey:`, which does not exist; the method with the check is
  `initWithTileData:localizationData:tileKey:`. Run 211 therefore says nothing about the limit of 500 KB.
- **Why Satellite ends Maps:** signal 11 in Celestial's `FigJPEGDecodeSessionCreateCVPixelBufferFromData`, called by VectorKit for the pictures of 3D
  buildings (`C3bLoader`). The decoder it was given is not a valid address (`0xa0000000`).
- Addresses in our logs are moved by a shift that changes; `task_threads` in the log gives it (here `0x5398000`).

Still a guess: that VectorKit gets no decoder because this phone lacks the iPhone's JPEG unit; and, as before, that the empty tiles are over the limit.

## Run 212 (flashed 24 Dec, KERNEL and SYSTEM, started 16:55:45; tiles still empty, Satellite ends a little later): large map tiles with the right name, Satellite without 3D pictures

- The part for tiles up to 4 MB now replaces the right method. `tools/iosbin/check_names.py` checks on the Mac that every class and method exists in
  iOS's shared cache.
- `geod` logs how each tile download ends: the server's answer, size, time, error number. Maps and `geod` log which sizes were read or refused. No
  places and no addresses of tiles.
- VectorKit gets the answer "not decoded" for the pictures of 3D buildings, which it handles, instead of using the invalid decoder. Those
  buildings may stay without pictures.
- The system image differs from Run 211 in one file. 32 hashes, all host tests pass.
- KERNEL sha256 `3c877e5f0e305f8dc3bee88788083c66d0210132d319e061475467023dca0f1e`, SYSTEM sha256
  `a4d1db86eb7b87ab7f15a3d6de083e84bcdb22075c3429a051b925e9acf5560b`.

**Result (pull 215).** The empty quarter and the city without streets are as before. Satellite opened without a map and ended Maps after a few seconds.

Proven:

- **The limit of 500 KB is not the reason.** The new part was in place in Maps and `geod`; the largest download was 274,922 bytes, and Maps read 60
  tiles and refused none.
- **`geod` throws tiles away.** The server answered 348 times with 200 and 31 times with 304. 215 times iOS then failed with GeoServices' error -11,
  "Tile data did not pass integrity check": the last 16 bytes must be the MD5 of the rest. The same sizes fail on every try, all between 43 and
  7,210 bytes. The check itself works: tiles of 46 bytes passed and were saved with 30. Another 48 answers were empty.
- **Satellite got past the first crash** ("not decoded" was used once) and ended in VectorKit's `RoadLoadJob`: it writes to address 0, because our
  driver had no graphics memory left. Maps used `0x37db000` of its 56 MB when it asked for another 2.5 MB.

Still a guess: which layers the rejected and empty answers belong to, and so whether they are the missing streets.

## Run 213 (flashed 24 Dec, KERNEL and SYSTEM, started 20:37:40; reason for the empty tiles found): twice the graphics memory for Maps, and which tiles are thrown away

- Maps gets two neighbouring parts of the graphics memory (112 MB) if they are free, otherwise one as before. While Maps is open, four other
  programs can have a part instead of five. The driver logs every further 16 MB in use.
- `geod` logs for each finished download the layer, the zoom level, the announced kind, the first 8 bytes and whether the checksum is right. Not the
  place. The check itself is unchanged. `check_names.py` also compares the two offsets used with iOS's shared cache.
- The system image differs from Run 212 in two files. 32 hashes, all host tests pass.
- KERNEL sha256 `50fda17ab04b74504970a263801c5c60ca30eb23ee40750e790c3d5999e0b973`, SYSTEM sha256
  `8e1ca26f8b323a12b035e800686e1940aeac08d4fb6abc9ea9a8cbbddcfe346c`.

**Result (pull 216).** Looked the same as Run 212: empty quarter, no streets, Satellite without a map and then the end of Maps.

Proven:

- **Why tiles are thrown away:** all 89 rejected downloads (70 of the street layer, 19 of layer 13) were still packed with gzip when iOS compared the
  checksum. The server calls them `application/x-gzip`. Others of the same kind had been unpacked and were fine. Among the rejected ones are zoom
  level 1 and city levels 7 and 8.
- **The larger graphics memory works:** Maps got 112 MB (`sz=0x7000000`) and did not run out.
- **The third reason why Satellite ends Maps:** VectorKit uses the iPhone's scaler chip (`AppleM2ScalerCSCDriver`) without looking whether it is there.
  It gets no run loop source and ends in `CFRunLoopAddSource`.
- From Apple's code: the satellite pictures themselves go through the iPhone's JPEG unit as well, so they could not appear.

Still a guess: why iOS unpacks some tiles and not others; and that the rejected tiles are all that is missing.

## Run 214 (flashed 24 Dec, KERNEL and SYSTEM, started 21:19:56; Satellite stays open but empty, tiles still missing): tiles unpacked, satellite pictures in software

- `geod` unpacks a tile that is still packed with gzip before iOS checks it. iOS's checksum stays in force, and zlib checks its own as well.
- Maps gets the JPEG unit and the scaler in software (`tools/iosbin/softpic.h`): pictures are unpacked with ImageIO into `420f` or `L565`, and smaller
  copies are averages. Requests run in the background, as with the chip, and can be cancelled.
- `tests/softpic_test.c` runs that code on the Mac with real JPEGs, surfaces and gzip data, also damaged ones. macOS cannot make an `L565` pixel
  buffer, so that one step is untested. Whether our graphics driver can draw `420f` pictures is open too.
- The log counts pictures made and failed. The kernel part is unchanged except for the list of allowed programs; the system image differs from
  Run 213 in one file. 32 hashes, all host tests pass.
- KERNEL sha256 `e6aa90c92cbce2302579019d12ebc4c7d99756f2fd4a7e917b5dfb1565b49aaf`, SYSTEM sha256
  `063f1cc58bd0fd1ff4385947d9453d3f57e4856667f3aaf2805d7b45043f7094`.

**Result (pull 217).** Satellite no longer ends Maps but shows no pictures; streets missing as before. The phone was on the user's home Wi-Fi for the
first time: tick and IP address.

Proven:

- **What is thrown away are the files of names, not the streets.** Unpacked, every rejected download starts with `VLOC` and `en`: names in English
  that belong to a map tile. The server puts no MD5 behind them. 235 rejections, all of this kind; tiles of streets (`VMP4`) all passed.
- **Unpacking them was wrong too:** iOS's reader calls `_GEOGunzip` on them itself, so they have to stay packed.
- **The software for pictures works:** 96 pictures made, 138 scaled, none failed.
- **Why Satellite is empty:** three jobs of the graphics chip failed with "no room for the geometry" (GP status 5), and after three failures an app gets
  no more graphics. Our Mesa gives a fixed 1 MB for that.

Still a guess: that iOS drops a street tile because its file of names was rejected.

## Run 215 (flashed 24 Dec, KERNEL and SYSTEM, started 21:41:36; streets, names and Satellite work): files of names accepted, more room for Satellite's geometry

- `geod`: if a download with a missing MD5 is a complete gzip file (its own checksum and length are right) and holds `VLOC` data, the MD5 iOS expects is
  added and the file stays packed. For these files gzip's checksum replaces Apple's; everything else goes through iOS's check as it came.
- Mesa: a program with a large part of the graphics memory (Maps) gets 8 MB instead of 1 MB for geometry, only in contexts that draw.
- Kernel part: too little room for geometry has its own code (0x94) and no longer counts towards the three failures.
- The driver's lines about memory in use now reach the log.
- The system image differs from Run 214 in two files. 32 hashes, all host tests pass.
- KERNEL sha256 `7bc12210c7d4c039f87ffb7d9c8c31a63fc4880b4cd0aa6e2909bf6bfe628522`, SYSTEM sha256
  `66ec2a296685d54804492c91ae390432b59ab81284fac3f0e567cc2fe2f3c57a`.

**Result (pull 218).** World view, streets, names and Satellite all show correctly and load in, but slowly (user's observation).

Proven:

- **iOS dropped street tiles because of their files of names.** 53 of those files got their checksum; not one download was rejected (Run 214: 235).
- **Satellite draws:** 200 pictures made, 294 scaled, none failed; 50,504 jobs of the graphics chip, none failed. The 8 MB for geometry are enough so far.
- Maps used up its 112 MB of graphics memory once (`used=0x6f48000/0x7000000`, one request of 960 KB refused). It went on, but a refused request
  ended Maps in Run 212, so a long look around in Satellite may still end it.
- Downloads: 239, median 0.3 s, nine in ten within 0.72 s, the slowest 11.2 s. 0.26 s of the median pass before the server's first answer. At best
  15 tiles finished in a second.

Still open: why tiles appear slowly. Most of a download is waiting for the server's answer; how much the processor adds is not measured yet.

## Run 216 (flashed 24 Dec, KERNEL and SYSTEM, started 22:01:18; tiles quicker, Wi-Fi symbol right): nine tile files at once, live signal for the status bar, third memory part for Maps

**Why tiles are slow (pull 218, iOS's code read in the shared cache).** geod never has more than three files on the way:
`_GEOSimpleTileRequesterScheduler sendNextRequestIfNecessary` goes on only while its list `_inProgress` has at most two. A street tile needs two
files (the tile and its names) and each takes about 0.3 s, mostly waiting, so about ten files a second is the most. That fits the 5 to 15 seen.

**Why the Wi-Fi symbol shows no strength (user, Run 215).** iOS changes it when message 39 with the signal inside comes from the driver. Ours never
sent one, and it only knew the signal from the last search for networks. That this is the whole cause is still a guess.

Changes:

- `j3wifid.c`: geod gets a list of our own in place of `_inProgress` that holds the same operations but gives a third of their number: nine at once.
- `wifi.c`, `wifi_net.h`, `wcn_msg.h`: the driver asks the chip for the signal every 5 s (command 2, as Samsung's driver does) and sends message 39
  when it changed by 2 dB, at least every 30 s. After three missing answers it stops asking until the next connection.
- `mali.c`: Maps gets three neighbouring parts of the graphics memory (168 MB), else two, else one. In Run 215 its 112 MB were really full.
- Measured: time for reading tiles, unpacking and scaling pictures (Maps' log), most files on the way (geod's log), time from the first frame of a
  TCP connection to its answer and the signal (counters 11 to 13 in "traffic", in place of small frames sent, received and frames to all).
- Host tests: signal answer, three parts, and the new list with a scheduler rebuilt on the Mac (never more than nine, all fetched).

To check: tiles quicker, symbol with strength, Wi-Fi stays connected (iOS may now act on a weak signal), no crash
in Satellite. Not changed: the chip's power saving, which may add to the waiting; the new times should show it.

**Result (user, and pull 219).** The Wi-Fi symbol shows the strength, Maps loads much quicker, Satellite works well, web pages load
well, and app icons are no longer stretched when apps open and close.

Proven by the logs:

- **Nine files at once:** the new list was in place and reached nine. At best 24 files finished in a second (Run 215: 15). Each file took longer,
  median 0.54 s instead of 0.30 s, so the gain is less than threefold. Other places were looked at than in Run 215, so this is no exact comparison.
- 250 downloads, none failed. 69 were empty: the server itself announced 0 bytes for them, so they are not lost files.
- **Signal:** the chip answers, values from -57 to -44 dBm.
- **Graphics memory:** Maps got 168 MB; the last mark in the log is 48 MB, and no request was refused. This session needed less than the one in Run 215, so
  the full 112 MB there were not reached again. No failed graphics job.
- **Round trip:** 89 ms on average for 43 new connections. No frame lost.

Still a guess: the chip's power saving may be part of the 89 ms. Not measured: how long saving and drawing a tile take. Maps' log had only
the first picture times in it, so reading and scaling cannot be judged yet.

## Run 217 (flashed 24 Dec, KERNEL only, started 22:16:51): the panel sleeps when the screen is off

Until now "off" meant black pixels; the panel, an S6E8AA5X01 OLED without backlight, stayed on (about 268 mA with a black screen, Run 160).

- `panel.h`, `disp.c`: when iOS has asked for display power off and the screen was black for 0.3 s, the panel gets Samsung's two commands: display off
  (28), 20 ms later sleep (10). On: wake (11), 142 ms later display on (29), so the picture comes about 0.2 s after the button. Commands and times are
  from Samsung's GPL source for this panel.
- The DSI host sends them in low power mode between two pictures, as Linux' `dw-mipi-dsi.c` does. That this works with the bootloader's setup is
  a guess until it has run. The panel keeps its supply and settings, and the picture is still being sent; switching those off as well is a later step.
- If a command does not go out within half a second, the panel is never put to sleep again until the next restart (black pixels as before), and "on" is
  repeated. An unknown DSI host is left alone. If iOS's power-off request is missing, the screen only goes black.
- `tests/panel_test.c`: a simulated panel that insists on its waiting times, 60,000 random button presses, commands that get stuck, days asleep. It
  found three faults before the first start, one of which would have kept the panel asleep for good after about 18 hours.
- Log: line `[J3D]`, upper halves of `offs` and `empty`: times asleep; state, failed commands, DSI status.

**Untested until it has booted.** To check: screen comes back every time, colours and brightness as before, current with the screen off.

**Result (var220, about 4 minutes of iOS):**
- **Proven:** the panel never slept. Times asleep 0, state "on", no command sent, although the screen went black 14 times. So the screen coming back
  with right colours, which was seen on the phone, says nothing about panel sleep.
- **Cause:** the code waited for iOS's request to power the display off, and that never comes on this port: `requests` is 0 here and was 0 in the logs of
  Runs 160, 161 and 215 as well. That should have been checked before building.
- Seen on the phone: power and Home wake the screen, also on battery; apps draw correctly. Swiping the Lock Screen stutters as in earlier runs.
  The brightness slider does nothing and never has: our device tree leaves out Apple's backlight and nothing passes the value on.
- Current on battery, screen black, four readings in about 100 s: 253, 246, 299 and 302 mA. As before (268 mA, Run 160); no saving, as expected.

## Run 218 (flashed 24 Dec, KERNEL only, started 22:24:54): panel sleep without iOS's request

- The panel sleeps after the screen was black for 1 s, whatever iOS requests. The next real frame wakes it, as before. Everything else is Run 217's.
- `tests/panel_test.c` follows the new time; all tests pass.

**Untested until it has booted.** This will be the first time that the panel gets a command from us. To check: `offs` upper half (times asleep) above 0, no
failed command; the screen comes back every time with the same colours; current with the screen off for 5 minutes on battery.

**Result (var221, about 6 minutes of iOS): works.**
- **Proven:** the panel was sent to sleep 7 times in the 11 times the screen had gone black by the last log line (the others were shorter than a second),
  no command got stuck, the DSI status is clean. Seen on the phone: the screen comes back every time, with normal colours.
- Current on battery with the screen off, compared at the same time after the start:

| Seconds after start | Run 217, panel on | Run 218, panel asleep |
|---|---|---|
| 119 | 253 mA | 221 mA |
| 151 | 246 mA | 219 mA |
| 183 | 299 mA | 270 mA |
| 215 | 302 mA | 269 mA |

  About 31 mA (11 %) less. After that it stayed at 269 to 272 mA for the rest of about 200 s. One run each, so the size of the saving is approximate.
- The remaining 270 mA are the rest of the phone; how they divide between processor, memory, Wi-Fi and the picture still being sent is not measured.
- Still a guess: that every wake was from a sleeping panel after the quick presses too; the log counts sleeps, not each single wake.

## Run 219 (flashed 24 Dec, KERNEL and SYSTEM, started 22:41:39, result pending): the brightness slider

- **Why it never worked:** iOS keeps the slider's value and saves it, but Apple's backlight driver has no hardware here and nothing passed the value on.
- `gles_mesa.c` (our graphics driver, which runs inside `backboardd`): follows `BKDisplayBrightnessInterface`, through which Settings and Control Center go,
  and hands the value to the kernel (selector 51, for `backboardd` only). After a restart it sends the value that iOS had saved.
- `panel.h`: Samsung's commands for the time that each line stays dark: unlock (F0 5A 5A), B2 with 0x00F (brightest) to 0x4EE (darkest) of about 0x500, take
  over (F7 03), lock (F0 A5 A5). Both ends are Samsung's own, so the slider cannot make the screen black. Set again after every wake.
- Not done: Samsung also changes the colour curve and a supply voltage with each step, from values stored in the panel. Low brightness may look tinted.
- A stuck command stops brightness and panel sleep until the next restart; the screen then goes black as before.
- `tests/panel_test.c`: the simulated panel now also checks these commands, random levels between random button presses, and stuck commands while dimming.
- Log: `requests` in `[J3D]` now holds the level (from bit 8) and how often it was set (from bit 20); `[J3BR]` lines from `backboardd`.

**Untested until it has booted.** Guesses: that the panel takes long commands the way it takes the short ones; that these values alone look right. To
check: slider in Settings and Control Center, colours at low brightness, the same level after sleep and after a restart, current at both ends.

**Seen on the phone:** the slider works. With a low brightness the screen flashes bright for a moment when it is turned on again,
then takes the right level.

**Result (var222):**
- **Proven:** the slider's values reach the panel: 96 changes from the lowest to the highest step, none refused, no command stuck. The value from before the
  restart was set again at the start. The panel slept 5 times out of 5.
- Current on battery with the screen on: 419 mA at the lowest step (one reading), 478, 485 and 609 mA at the highest. The phone was in use, so this is only
  a first impression of the saving.
- **Music blocks the phone:** the app opened as "iTunes" was Music (`com.apple.Music`). It used about 2 s of CPU time and then almost none; iOS never got its first picture.
  Each unlock then waited for Music's scene, so only the wallpaper was shown. SpringBoard itself was idle, not hung. No crash report.
- **Why iOS did not close it:** our own limit from Runs 135 and 137 gave every app two hours to start and to answer (Apple: 20 and 10 s), made for a phone that needed
  minutes to start Setup.
- Still a guess: why Music hangs. The sound services are missing on this port, and SpringBoard's own sound controller is not available either.

## Run 220 (flashed 24 Dec, KERNEL and SYSTEM, started 22:53:58): no bright flash when the screen comes back, hung apps are closed

- **Cause (from what was seen):** the panel forgets its brightness while it sleeps. Run 219 lit it first and set the brightness a moment later.
- `panel.h`: after the wake command and its 142 ms the brightness is set while the panel is still dark, then 20 ms for one picture, then display on. The
  screen comes about 0.05 s later than before.
- `tests/panel_test.c`: the simulated panel now forgets its brightness too. With the old code the test fails with exactly this flash; with the new
  code it passes, also when the DSI host stops at any moment of waking.

**Untested until it has booted.** To check: low brightness, screen off for 5 s, on again with power and with Home: no flash.
- `j3probe.c`: an app gets 60 s to start and 20 s to answer later, then iOS closes it as on an iPhone. iOS should also write a report with the place where
  Music waits. This is a second, unrelated change in the same build: it cannot affect the panel, and the panel cannot affect it.
- To check as well: open Music once, wait, and see whether the Home Screen comes back by itself.

**Result (var223, about 5 minutes of iOS): both fixes work.**
- **Seen on the phone:** no flash any more, the screen comes back every time also after quick presses, Settings, Safari and the other apps stay open, and the Home
  Screen comes back by itself after Music.
- **Proven:** no panel command failed. Music was closed about 61 s after its start, 20 s after it had reported itself ready; the waiting unlock then finished
  0.1 s later.
- **Correction to Run 219:** Music did report itself ready, 40 s after its start, in both runs (39.9 and 40.0 s). It then still did not answer. Two runs with the
  same 40 s and hardly any CPU time point to waits with a fixed time limit, not to a busy app.
- **No report from iOS:** the services that write crash reports (`com.apple.ReportCrash*`) are switched off in our system image, so none could come. The
  expectation above was wrong.
- Still a guess: which service Music waits for. `mediaserverd` (sound), `mediaremoted`, `itunesstored` and `itunescloudd` are all switched off. This belongs to the sound batch.

## Run 221 (flashed 24 Dec, KERNEL and SYSTEM, started 23:07:26): what is awake with the screen off (measuring only)

**From Run 218's log (about 200 s with the screen off, 270 mA):**
- All programs together used 0.06 to 0.25 s of processor time in most 10 s stretches (one of 0.73 s, `configd` and `wifid`): about 1 % of one core. Programs are not what costs the current.
- Core 0 was interrupted 517 to 523 times a second by timers, core 1 501 to 505 times. About 500 of these on each core are our own debug timer (`emmc.c`, every 2 ms since
  Run 167, to catch late wake-ups). iOS itself needs about 20 a second on core 0 and 1 to 5 on core 1.
- Nothing in this port changes the processor's clock: about 1.5 GHz (Run 141), also with the screen off.

**Added, reading only:** line `[J3N]` every 32 s: power state of every part of the chip (processor, graphics, camera and video, modem), clocks that are on, timer
interrupts of both cores, and how often each core was idle. `smp.c` (`j3_power_read`), selector 52 for SpringBoard only, `j3probe.c`. The torch now uses
the same connection code (`svc_call`).

**Untested until it has booted.** To check: line `[J3N]` with sensible values, torch still works, current with Wi-Fi on and off.

**Result (var224, about 11 minutes of iOS), on battery, screen off:**

| | Wi-Fi on (7 readings) | Wi-Fi off (7 readings) |
|---|---|---|
| Current | 263 to 271 mA | 216 to 217 mA |
| Core 0 idle | 97 to 99.7 % | 99.5 % (78 % in the first reading, while the phone was still in use) |
| Core 1 idle | 88 to 90 % | 94 to 95 % (71 % in the first) |
| Timer interrupts, each core | about 500 to 520 a second | the same |

- **Proven:** Wi-Fi costs about 49 mA when nothing is loaded. Part of it is our driver: core 1 is busy about 5 % more with it.
- **Proven:** the cores are idle nearly all the time, yet the phone draws 217 mA. So most of it is not computing but parts that stay switched on.
- **Power states with the screen off** (`[J3N]`, 0 = on, 7 = off): off are cores 3 and 4, camera and video, and most of the modem. **On are the graphics chip**, although nothing
  is drawn, and three blocks that Samsung's names give to the modem: CP0_ARM9_1, CP0_CEVA_0, CP1_CA5. The modem is not used by this port.
- The torch works through the shared code (step 10, then 0, no error).
- Still a guess: how much each of these parts draws, and whether the bootloader left the modem blocks on for a reason. Any change to them needs care; the modem's
  partitions are not touched in any case.

## Run 222 (flashed 24 Dec, KERNEL only, started 23:33:00): graphics chip off and fewer wake-ups while the screen is off

Both only while the screen is black, and both end with the first picture after that.
- **Debug timer** (`emmc.c`): looks for late wake-ups every 25 ms instead of every 2 ms. It caused about 500 interrupts a second on each core. A late wake-up can
  then last up to 25 ms, as before Run 167.
- **Graphics chip** (`chip.h`, new; the chip's own part of `mali.c` moved there): after a second without a job the worker thread puts it into reset and takes its power
  away. Before the next job it is switched on like at the start; page tables and memory stay, the chip is told about them again. If it does not answer, its power is
  cut once more; if that fails too, that picture is lost and the next one tries again.
- A service call that wrote to the chip directly now leaves that to the worker, since the chip may have no power at that moment (the phone would hang).
- `[J3N]`, 12th word: times switched off (upper half), failed wake-ups (15:12), longest wake-up in ms (11:0).
- **Tested on the Mac** (`tests/chip_test.c`): a simulated chip that stops the test at any access without power or in reset; 3,000 rounds of sleep, wake and restart,
  a chip without power, and one that does not answer. All host tests pass.
- **Not known until the phone has run it:** whether the real chip comes back every time, how long that takes, and how much current either change saves.
- Found while reading the finished build again, before flashing: after a failed wake-up the driver would still have changed the chip's clock without power. Fixed, and tested.

**Result (var225, about 20 minutes of iOS): both changes work, but save almost nothing.**

| Screen off, on battery | Run 221 | Run 222 |
|---|---|---|
| Wi-Fi on | 263 to 271 mA | 263 to 267 mA |
| Wi-Fi off | 216 to 217 mA | 214 to 218 mA |
| Timer interrupts, each core | about 500 to 520 a second | about 41 a second |
| Graphics chip | on | off |

- **Proven:** the graphics chip was switched off 8 times and came back every time, no failed wake-up; the longest took about 37 ms. No failed graphics job. User report:
  everything looked right.
- **Proven:** 12 times fewer interrupts and no power for the graphics chip change the current by about 2 mA at most, which is no more than the readings vary.
- Core 1's idle share reads 50 to 78 % here (90 to 95 % in Run 221). The looks are now 25 ms apart and may fall together with regular work; the two are not comparable.
- **Found in the code: idle cores never rest.** The kernel's idle routine calls a helper at 0x800c835c whose wait instruction (WFI, 0x800c838c) was replaced by one
  that does nothing in Run 125, because the phone froze after about 113 s with it. So an idle core runs round this loop at about 1.5 GHz all the time.
- **This corrects Run 221:** "the cores are idle nearly all the time, so most of the current is not computing" was wrong. Idle here only means that no program runs.
  The note in Run 151 that the idle code "has no WFI" was wrong too: it had one, and we had removed it.
- Still a guess: that this loop is the largest part of the 215 mA (likely, not measured), and why WFI froze the phone. First suspect: the chip's power management
  switches a core, or the whole processor block, off when it waits, unless told not to (Run 151 already noted a core's auto-shutdown bit).

## Run 223 (flashed 24 Dec, KERNEL only, started 23:59:18): idle cores really rest while the screen is off

- **Likely reason for the freeze of Run 125** (from Samsung's `pm-scx35.c`, not proven): this chip can stop the clock of the whole processor block when all its cores
  wait. The interrupt controller, which has to wake them, is in that block. Samsung opens a second way to wake it; this port has none. The chip can also take the power
  from a waiting core, the block or the bus.
- `rest.h` (new): when the screen has been dark for 3 s, all these settings are switched off (10 registers, only the listed bits) and read back. If one bit stays, the
  cores never rest. Otherwise the idle routine executes a real WFI again. With the first picture after that it goes back to the loop.
- The kernel's WFI (0x800c838c, a nop since Run 125) now branches to `exy_idle_wait` (`taps.S`). Interrupts are masked there, so one that is already waiting ends the
  WFI at once. The debug timer still wakes the cores every 25 ms.
- Start-up and use with the screen on are unchanged, apart from that branch.
- `[J3N]`: of three lines one is as before, one shows the rest settings from before the first rest, one those of now, with the number of rests of each core.
- **Tested on the Mac:** `tests/rest_test.c` (only the listed bits change, a bit that stays means no rest, screen on ends it, clock wrap); the branch and the code it
  leads to checked in the finished image; all host tests pass.
- **Risk:** the phone may freeze with the screen off. Then battery out, and Run 222 can be put back from TWRP.

**Result (var226, about 17 minutes of iOS): works, no freeze, about 40 mA less.**

| Screen off, on battery | Run 222 (loop) | Run 223 (rest) | Less |
|---|---|---|---|
| Wi-Fi on | 263 to 267 mA | 223 to 229 mA | about 41 mA (15 %) |
| Wi-Fi off | 214 to 218 mA | 174 to 179 mA | about 39 mA (18 %) |

- **Proven:** idle cores can use WFI on this port. Each core rested more than 640,000 times. The screen was off for over 10 minutes in all; the old freeze came within
  2 minutes. The screen came back every time, and a 2-minute timer woke the phone with the screen off (user report: all tests went well).
- **Settings before the first rest:** AP_SYS_AUTO_SLEEP_CFG = 0x3b, so the clock of the whole processor block **was** set to stop when all cores wait, and MCU_PAUSE bit 4
  (sleep with the cores) was set. So was automatic power-off for the processor block, cores 0 and 1 and the bus system. All were cleared and stayed cleared.
- **Very likely, not proven:** the stopped clock was the freeze of Run 125. Everything was cleared at once, so it is not known which setting it was.
- The graphics chip slept 9 times, no failures, longest wake-up about 51 ms.
- **Still open:** each core leaves its rest about 1,200 to 1,300 times a second, with only about 41 timer interrupts. Something else wakes them, and each time the idle
  routine cleans the cache and forgets its address translations. Finding it may save more.

## Run 224 (flashed 25 Dec, KERNEL only, started 00:22:12): idle cores rest with the screen on too

- `rest.h`: from 150 s after the display started, idle cores rest whatever the screen does. Before that nothing changes, so start-up is as it was. The settings that
  could stop a waiting core are cleared and read back at the start, each time the screen goes on or off, and once a minute; if a bit stays, the cores do not rest.
- **What ends each rest** is counted for each core: after the WFI the interrupt controller is asked which interrupt waits (`GICC_HPPIR`, `GICC_AHPPIR`; this does not
  take it), and the core whether it sees an IRQ or FIQ. Also how long it rested. Two new kinds of `[J3N]` lines show it (0x5733, 0x5734 in word 5).
- **Tested on the Mac:** `tests/rest_test.c` (nothing before the start, every change of the screen, a bit that comes back or stays, the counting); hook and function
  checked in the finished image; all host tests pass.
- **Risk:** a freeze or slower touch while the phone is used. Then Run 223 can be put back from TWRP.

**Result (var227, about 10 minutes of iOS): works; what wakes the cores is found, and it is a fault of ours.**

- **Proven:** with the screen on and hardly used, core 0 rested 69 to 81 % and core 1 81 to 82 % of the time; with the screen off 88 to 90 %. No freeze in the log.
- **Current: not measured.** The phone was on the charger the whole time. How swiping and touch felt has not been reported yet.
- **What ends the rests** (screen off, each core): its own timer 1,100 to 1,250 times a second (interrupt 60 on core 0, 61 on core 1), our debug timer 35 to 95 (63, 15), signals
  from the other core 9 to 23 (0). Yet the interrupt handler of that timer hardly ever runs: about 41 timer interrupts a second in all.
- **Cause, from the code:** the idle routine waits with interrupts masked. The timer ends the wait, but before interrupts are allowed again the routine sets the timer
  anew, and our `exy_set_decrementer` clears the waiting interrupt first. So the wake-up is thrown away. Since the time has already passed, the kernel asks for its
  smallest value, 10 ticks: less than a millionth of a second on an iPhone, 0.3 ms with our 32 kHz clock. By then the core waits again, masked, and the same repeats
  until some other interrupt comes, mostly our debug timer.
- **This fits the counters that have been in the log since Run 167:** with the screen off nearly every look (40 of 41 a second, both cores) finds a timer that is overdue; with
  the screen on 90 to 200 a second. So timers of iOS often ran late: up to about 2 ms with the screen on, 25 ms with it off, and before Run 167 up to 25 ms always.
- Still a guess: how much smoother or more economical the phone gets with this fixed. The fix: when a timer that has already gone off is set anew, keep its interrupt waiting.

## Run 225 (flashed 25 Dec, KERNEL only, started 00:53:14): timers of iOS no longer go off late

- `decr.h` (new, was part of `exy_set_decrementer`): before the timer is set anew, look whether its interrupt is still waiting in the interrupt controller. If so, keep it
  waiting (`GICD_ISPENDR`), so that the handler runs as soon as interrupts are allowed and the kernel serves the timers that are due. Both cores.
- **Tested on the Mac** (`tests/decr_test.c`): a core, its timer, the interrupt controller and the kernel's idle and timer code in small. With the old behaviour the test shows
  the fault of the phone: 744 waits a second, timers 12 ms late on average, 25 ms at worst (debug timer every 25 ms). With the fix: 60 waits, 0.03 ms on average, 0.3 ms at worst, also
  without the debug timer. The code was also checked in the finished image; all host tests pass.
- The debug timer stays as it is, so the counters of late timers show whether the fix works on the phone.
- To make room in the small area for early code: the restart function moved to the later area, and the green block at the bottom during start-up blinks instead of moving.
- `[J3N]` 0x5733 and 0x5734, word 5: bits 15:4 count the interrupts kept, / 16.
- **Risk:** every wait on the phone depends on this code. If it is wrong, the phone may freeze or be slow from the start. Then Run 224 can be put back from TWRP.

**Result (var228, about 14 minutes of iOS, unplugged): the fix works.** User report: apart from the first time, swiping on the lock screen is much smoother; nothing abnormal.

| Each core | Run 224 | Run 225 |
|---|---|---|
| Ends of its rest by its own timer, screen off | 1,100 to 1,250 a second | about 200 a second |
| Looks that found a timer overdue, screen off | about 40 a second (nearly all) | 1 to 2 a second |
| The same, screen on, hardly used | 170 to 180 a second | 17 to 28 a second |
| Rested, screen off | 88 to 90 % | 92 % |

- **Current:** screen off with Wi-Fi on 220 to 222 mA (Run 223: 223 to 229). Screen on, Home Screen, not touched, Wi-Fi on: 363 to 366 mA. There is no earlier value
  under the same conditions to compare that with (Run 224 was on the charger).
- The 200 timers a second on each core are ones that somebody asked for; some are our Wi-Fi driver, which looks for data every 10 ms.
- **Start-up is not faster:** the user saw the lock screen after about 1 minute, but by the log iOS built it 55.7 s after its start, and 55.5 s in Run 224.
- **The fix does not work until the cores rest.** Overdue timers stayed at 54 to 156 a second until about 215 s, then fell. Before that an idle core runs round its loop and sets the timer
  anew each time, so the smallest value (10 ticks) never runs out. The first swipe came at 89 s. That fits the stutter of the first swipe (likely, not proven), and means
  that start-up itself still runs with late timers.

## Run 226 (flashed 25 Dec, KERNEL only, started 01:14:04): timers on time during start-up, slower debug timer

- `rest.h`: idle cores rest from 5 s after the display started (was 150 s). Timers are only on time once they do (Run 225).
- `emmc.c`: once the cores rest, the debug timer runs every 25 ms with the screen on too, instead of every 2 ms. If the rest is refused, it stays at 2 ms.
- All host tests pass; no new code paths, only when they begin.
- **Risk:** a freeze during start-up. Then Run 225 can be put back from TWRP.
- **Wi-Fi at start-up (asked for by the user, for a later run):** `wifi_thread` waits 120 s before it touches the chip, a precaution from its first runs. Not changed here,
  so that a problem at start-up has only one possible cause.

**Result (var229, about 13 minutes of iOS, unplugged): works, no problems, but neither faster to start nor more economical.**

| | Run 225 | Run 226 |
|---|---|---|
| Looks that found a timer overdue, 87 s to 215 s after the start, each core | 54 to 156 a second | 0 to 3 a second |
| The same later, screen on | 17 to 30 a second | 1 to 3 a second |
| Timer interrupts, screen on, Home Screen, not touched, each core | about 700 to 750 a second | about 245 to 290 a second |
| Current, screen on, Home Screen, not touched, Wi-Fi on | 363 to 366 mA | 362 to 365 mA |
| Current, screen off, Wi-Fi on | 220 to 222 mA | 222 to 224 mA |
| iOS builds the lock screen | 55.7 s after its start | 55.4 s |

- **Proven:** the cores can rest from 5 s after the display started; timers are on time from then on; the debug timer is no longer needed to serve them.
- **Proven:** the slower debug timer saves no current that can be measured. What is left (223 mA with the screen off) must be sought elsewhere: Wi-Fi, processor speed, memory, modem parts.
- **Start-up:** 1:02 from the black screen to the lock screen by the user's stopwatch. The three last runs are within 0.3 s, so late timers were not what it waits for. Not known yet what it is;
  that belongs to the Speed batch.
- User report: the first swipe is much better but still not as smooth as later ones; nothing feels slower. It came about 9 s after the lock screen was built, so iOS was probably
  still busy starting (a guess).

## Run 227 (flashed 25 Dec, KERNEL only, started 01:33:57): Wi-Fi soon after start-up

- `wifi_thread` waited 120 s before it touched the chip. Now it starts 10 s after iOS has given the graphics chip its first picture; if that never happens, after 120 s as before.
- Why not simply a shorter time: it is not known when `wifid` starts, only that launchd starts it right after SpringBoard. The interface has always appeared after `wifid` was
  running, and that order is kept (likely, not proven for the new moment). The files the driver needs are on SYSTEM, which must be mounted by then; with a picture of iOS it is.
- All host tests pass.
- **Risk:** Wi-Fi may not come up, or start-up may get slower because both happen at the same time. Then Run 226 can be put back from TWRP.

**Result (var230, about 6 minutes of iOS): works.**

- **Proven:** 87 s after the start the Wi-Fi chip already had its programs and was running (first line of the log about it); in Run 226 the first such line came at 183 s. The traffic counter
  reached at 119 s what it had at 183 s in Run 226, so Wi-Fi is up about a minute earlier.
- **Start-up is not slower:** iOS built the lock screen 55.3 s after its start (Run 226: 55.4 s). User report: the first swipe felt good, and Wi-Fi connected again.
- Late timers stay at 1 to 2 a second; screen on, Home Screen, not touched: 360 to 366 mA, as before.
- **Not tested:** Wi-Fi after some time with the screen off. The screen was never off in this log.

## Run 228 (flashed 25 Dec, KERNEL only, started 17:13:17, result pending): Wi-Fi power saving

- Right after opening the interface the driver now sends Samsung's setup command 40 with the value 3 (`wlan_cmd_set_psm_cap`, "normal mode"): the chip may sleep between the
  network's beacons. Samsung's driver always does this; ours never did. If the chip does not answer within a second, everything goes on as before. Its answer is in the log
  (`[J3W]`, upper half of the first word after the magic: `0102` expected).
- With the screen off the driver looks for new data every 30 ms instead of 10 ms (still every 1 ms while data is coming), and asks for the signal every 30 s instead of 5 s.
- Not used yet: Samsung's command for "screen off" (38) and the filter for messages to everybody (45).
- All host tests pass, with a new one for the command's bytes.
- **Guess:** this lowers the about 45 mA that Wi-Fi costs with the screen off (Run 223). **Risk:** slower answers or a lost connection; Run 227 can be put back from TWRP.

**First numbers (var231), a run of 5 minutes on an almost empty battery:** the chip took Samsung's setup command (answer `0102`, as expected), and Wi-Fi connected. With the screen off
252 to 271 mA at 3.4 V, so no saving can be seen yet; the short time and the low voltage make this a poor comparison.

**Not tested yet (25 Dec):** the battery was too low for the test steps; to be done again with a full battery. The build stays on the phone.

### Open: the phone switches itself off after a long time (user report, 25 Dec)

- Reported after Run 227: at some point iOS "fully shuts off" by itself, after less than about 30 minutes; the phone could be started again afterwards, so the battery was not empty.
- What the logs show: Run 212 ran for 3 hours 2 minutes, nearly all of it on battery, and ended with the way into TWRP. The battery went from 99 % to 42 % and the loss got quicker
  towards the end. No log so far clearly ends in a switch-off by itself. Since the processor rests (Run 223) no logged run was longer than about 20 minutes, so a new fault there is not excluded.
- One start in the older logs fits: the first of two starts of Run 212, without a flash in between. Its log ends after 1476 s (24.6 minutes) at about 88 %, right after HOME was pressed,
  with no hold of the TWRP buttons in the log; the last seconds may be missing. iOS's kernel was running again about 49 s later. Shortly before, touches were logged while the screen was off.
  Whether the phone went off by itself there is not proven. If so, the fault is older than the resting processor.
- Second user report, same day: left in iOS overnight and found off; started again, found off about 5 hours later; started again, found off after less than 30 minutes. The battery is now quite low.
- **Proven for these switch-offs (var231): the battery ran empty.** The night's run (Run 227's build) lasted 10 hours 41 minutes with the screen off and used about 2,230 mAh, 209 mA on
  average. The voltage fell to 2.72 V, then the log ends. The next start began at 3.19 V, 0 %, and ended after 5 minutes at 2.92 V. An earlier entry said that the first report rules this out; that was wrong.
- The start of Run 212 that ended at about 88 % is not explained by this and stays open.
- **To fix soon:** going down to 2.7 V is harmful to the battery, and losing power while files are written can damage the storage. Our driver has to make iOS warn and shut down properly. In the night's run
  the level said 2 % at 3.37 V, 107 minutes before the end, and 0 % 22 minutes before the end; 3.3 V was reached 17 minutes before the end.
- **Also found: Wi-Fi was lost after about 37 minutes with the screen off** (chip's reason 196) and did not come back: the next tries were refused with status 1, then none succeeded for 10 hours,
  although iOS kept looking for networks. Whether the router or hotspot was still there at night is not known.

## Run 229 (flashed 25 Dec, KERNEL only, started 18:27:33, result pending): shut down before the battery is empty, and really switch off

- **Empty battery:** `battery.c` tells iOS "critical" when the battery, without a charger, stays below 3.40 V for 30 s (the drop from the present current is taken out, so a short load does not
  count). SpringBoard then shuts down at once; that is Apple's own rule, read from its code. If the voltage goes on below 3.25 V for a minute, our kernel switches the power off itself.
- **Checked on all 62 starts in the log:** it acts in the two that ran empty, 20 minutes before the end of the night's run, and in no other.
- **Really off:** until now, when iOS had shut down, our kernel went on running with a dark screen and used up the battery. It now switches the power off as Samsung's kernel does (`pwroff.h`; SC2723
  registers 0x814, 0x950, 0x810). With a charger connected the phone should start again and show Samsung's charging picture (guess).
- Charging itself is not touched. Contains Run 228's Wi-Fi power saving.
- In the log: upper half of the first `[J3B]` word, 1 = iOS was told, 2 = switched off by us.
- New host tests for the limit and for the order of the power-off steps; all pass.
- **Not proven yet:** that iOS's shutdown gets through to our code on this port, and that the power-off works on the phone. Easy to try with "slide to power off".

**First part, reported 25 Dec:** the "slide to power off" test was done and no problem was reported. The log of it is not read yet, so how the shutdown got to our code is still open.
The Wi-Fi part waits for a full battery.

## Run 230 (flashed 25 Dec, KERNEL only, started 18:39:09, result pending): the vibration motor, from our own kernel

- One buzz of half a second, 10 s after iOS has drawn its first picture (`motor.c`, `motor.h`). Same register steps as Samsung's driver, which was felt in TWRP the same day (`docs/SOUND.md`).
- Limits: at most one second in one go; switching off is tried five times and again every 0.1 s if it failed; the motor is stopped before a restart or power-off. If the kernel crashed during that half
  second, the motor could stay on until the battery is taken out.
- In the log: `[J3D] torch`, second word, bits 8 to 15: 80 = buzzed without an error, 40 = iOS drew nothing, 81 to 83 = clock, voltage or switching on failed, 84 or more = switching off failed.
- iOS does not use the motor yet. Its kernel names it as part of the sound hardware (`audio-data,vibrator`), so vibration for alerts probably needs the sound service (guess).
- Contains Runs 228 and 229; their Wi-Fi test on a full battery can be done with this build.
- New host test; all tests pass. **Not proven yet:** anything on the phone.

**First part, reported 25 Dec:** one short buzz was felt and the phone works as before. **Proven:** our kernel can drive the motor. The logs confirm it (see Run 231). The Wi-Fi part waits for a full battery.

## Run 231 (flashed 25 Dec, KERNEL only, started 18:48:38, result pending): a beep from our own kernel

- 10 s after iOS has drawn its first picture: a short buzz (0.2 s), a second later one 1 kHz beep of half a second. `sound.c`, `sound.h`; plan and sources in `docs/SOUND.md`.
- Order as in Samsung's driver: supplies, main chip, way to the speaker, amplifier with its voltage limit, data over two DMA channels without interrupts; then everything off again, also after an error.
- Peak 12 dB below full, the level heard in TWRP. The mixer's equalizer is off, because we do not have Samsung's values for it, so the loudness may differ a little.
- The host test compares the end state with the registers read in TWRP while Samsung's driver played, and checks that the amplifier never goes on without its voltage limit and always goes off.
- In the log: `[J3D] torch`, second word, bits 16 to 23. e0 = all done, counter ran, both channels took their samples. 01 to 05 = stopped at registers, supplies, main chip, way to the speaker,
  amplifier; bit 4 = switching off had an error; ff = did not come back.
- Contains Runs 228 to 230. All tests pass. **Not proven yet:** anything about the beep on the phone. The main risk is a freeze during the beep.

**First part, reported 25 Dec:** the beep was heard and was clean, and the phone works as before. **Proven:** our kernel can play sound through the speaker, with DMA and without Samsung's driver.
The Wi-Fi part waits for a full battery.

**From the logs (var232):** `[J3D] torch`, third word, `00e08000` in Run 231: the beep went through all steps, the mixer's counter ran, both channels took all their samples (e0), and the motor went on
and off without an error (80). In Run 230 `00008000`: the same for the motor. Run 229: the phone went dark with "slide to power off" and started again normally (seen by the user); the logs
have no line of their own for the moment of switching off, so that it was really without power is not proven by them.

## Run 232 (flashed 25 Dec, KERNEL and SYSTEM, started 19:08:19; the service stays up): iOS's sound service, once and watched

Step 3a of `docs/SOUND.md`. No sound is expected; the question is why `mediaserverd` ended in Runs 69 and 77.

- `/usr/libexec/j3mediad` (new, `j3mediad.c`) waits two minutes, hands Apple's job for `mediaserverd` to launchd (`SubmitJob`), without automatic restarts, looks once a second for three minutes
  and takes the job away again (`RemoveJob`), at once if the service ends. Before and after that launchd does not know the service, so nothing waits for it. Log: `/var/log/j3mediad.log`.
- `mediaserverd` loads `/usr/lib/libj3media.dylib` (new, `j3media.c`): writes where a crash or an exit came from and where its threads wait, with iOS's own messages, to
  `/var/mobile/Library/Logs/j3media.log`. After a crash it ends quietly, because in Run 77 iOS's handling of that crash stopped the phone.
- SpringBoard asks for the sound controller only once, at the start (until now once a minute), so it cannot hang on the service during the test.
- The test buzz and beep of Run 231 are off (`TEST_AT_START`). Contains Runs 228 to 231.
- SYSTEM: three new files (the service file reuses the switched-off `com.apple.crash_mover.plist`, so that it belongs to root), three changed ones. Trust cache: 35 hashes.
- Read in launchd's code: `SubmitJob` checks only the form of the request. **Not proven yet:** that it accepts this one on the phone.

**Result (user):** nothing unusual, no freeze, restart or slowness.

**Proven by the logs (var233):**

- launchd accepted the job (`submit: 0`), the service started within a second as process 51 and ran the whole three minutes without a crash. `remove: 36` means "in progress"; a moment later it was gone.
- It loads all sound plug-ins: AirPlay, Bluetooth, Apple's dummy device and `VirtualAudio`. So plug-ins do load on this port. Afterwards its main thread waits for requests, as it should; 6 to 8 threads at the end.
- `VirtualAudio` says once "Unknown device!" and that a property `rtcf` is unknown, and goes on. The unknown device is probably the dummy (guess).
- An old crash report was still on the phone (`mediaserverd`, dated 2016-08-19 by the clock that was wrong until Run 159). The abort is a C++ exception in `HDR.videoprocessor`, called from
  Celestial and MediaToolbox: camera software, not sound. So the missing `Codec` was **not** the reason for that crash.

**Still a guess:** why the HDR code no longer fails; it may need graphics, which did not work then. Not tested: the service with programs using it, and for longer than three minutes.

## Run 233 (flashed 25 Dec, KERNEL and SYSTEM, started 19:31:35; plug-in loaded, device refused): our own silent sound device

Step 3b of `docs/SOUND.md`.

- New plug-in `/Library/Audio/Plug-Ins/HAL/J3Codec.pdev` (`j3codec.c`, `j3codec.h`): device `Codec`, 16 bit stereo at 44100 Hz, one output of the kind "speaker". It has the same 15 functions as Apple's
  dummy device and answers the same questions. It takes what iOS wants to play and counts it; nothing goes to the speaker.
- It logs questions that it cannot answer, what iOS sets, and calls, samples and the loudest value of the sound, to `/var/mobile/Library/Logs/j3media.log`.
- The helper starts the service two minutes after iOS, as in Run 232, but watches it for 15 minutes (three before), so that apps can use it. SpringBoard still leaves it alone.
- KERNEL changes only by the list of trusted programs (36). All tests pass, new: `tests/codec_test.c`.
- **Not proven yet:** that CoreAudio loads the plug-in, that `VirtualAudio` accepts it as the phone's sound chip, and that iOS sends it sound. The order of some arguments when iOS hands over a buffer is
  taken from the dummy device and logged once.

**Result (user):** all steps done; Notes kept up with typing, nothing slow, and **Music stayed open** (it always closed after about a minute before).

**Proven by the logs (var234):**

- CoreAudio loads our plug-in and makes the device; `VirtualAudio` recognises it as `Codec` and then refuses it: "The HAL returned input stream size of 0". It wants a microphone side too.
- The service ran without a crash from start to restart, about six minutes, with programs using it: from 19:36:59 they asked for ways to play, each refused with "Route change failed: noct" because there was no device.
- Our device could not answer `saft` (safety offset): the name was misread from the dummy device, like two others. Publishing its parts ended with an error, `who?`, probably for that reason.

**Still a guess:** that Music stays open because the sound service answers now; it fits, and nothing else changed for Music.

## Run 234 (flashed 25 Dec, KERNEL and SYSTEM, started 19:45:55; device accepted, playing refused): the sound device with a microphone side

- `Codec` now has a second stream, from a microphone that gives silence, with the source name `imic`, by which `VirtualAudio` makes the port of the built-in microphone. The speaker's source is `ispk`.
- The three misread names are right, and all names that the dummy device answers were compared by a script. `tests/codec_test.c` checks both sides.
- Still silent, still 15 minutes, SpringBoard still leaves the service alone. KERNEL changes only by one hash.
- **Not proven yet:** that `VirtualAudio` accepts it now, and that sound arrives.

**Result (user):** all test steps done; nothing froze or closed, and Music stayed open.

**Proven by the logs (var235):**

- **iOS accepts our sound device.** `VirtualAudio` made the `Codec` device with speaker and microphone, no refusal; all four parts were published without an error (that error in Run 233 is gone).
- iOS sets our volume in dB (-30, then -36) and mute.
- **Programs try to play and are refused at the start:** 26 times CoreAudio set `goin` to 1 on our device (start the hardware) and each time playing ended with "Unable to start IO", `nope`. Our plug-in refused `goin` with an error; Apple's dummy device takes it. No sample reached us.
- The service ran without a crash until the restart, more than a minute of it with programs trying to play.

**Still a guess:** that the refused `goin` is the only cause. CoreAudio's code passes an error from it upwards; the `nope` itself comes from the combined device that iOS builds around ours, and that step was not traced. The message "Category crnp is not supported" also still appears; its meaning is not known.

## Run 235 (flashed 25 Dec, KERNEL and SYSTEM, started 19:58:43; playing starts, samples not counted yet): the sound device can be started

- `goin` = 1 and 0 start and stop the device, with a log line (`J3C run`) that also counts the samples so far. All names that Apple's dummy device takes are taken now.
- Volume and mute are remembered and given back; the speaker step (3c) will use them.
- Still silent, still 15 minutes, SpringBoard still leaves the service alone. KERNEL changes only by one hash.
- **Not proven yet:** that playing starts and samples arrive (`J3C first buffer`, `J3C sound`).

**Result (user):** the same as Run 234: everything normal, Music works and stays open.

**Proven by the logs (var236):**

- **iOS starts and stops our device and plays through it.** Two times on and off, no "Unable to start IO" any more, and CoreAudio called our `WriteToStream` 3,450 times (0xd7a). So the refused `goin` was the cause in Run 234.
- No crash of the service; storage check fine.
- **We counted 0 samples, a mistake of ours:** we waited for `AcquireIOBufferForStream`, which nobody calls. CoreAudio's code shows that `WriteToStream` and `ReadFromStream` get CoreAudio's own buffer as their last argument, with a time stamp before it.
- iOS sets the volume to -30 or -36 dB, often.

**Not known:** what "Category crnp is not supported" / "Route change failed: noct" means. It comes in bursts from 20:03:18 on, and does not stop the device from being started.

## Run 236 (flashed 25 Dec, KERNEL and SYSTEM, started 20:13:36; real sound arrives): the sound device takes the samples

- `WriteToStream` measures the samples from CoreAudio's buffer (loudest, count, first real ones for the format, place in time); `ReadFromStream` fills the microphone's buffer with silence.
- Each new buffer address is first tried by the kernel (`vm_read_overwrite`), so that a wrong guess is a log line (`J3C bad buffer`) and not a crash.
- Lines have the timer's ticks (32768 per second), to compare our clock with the samples.
- Still silent, still 15 minutes, SpringBoard still leaves the service alone. KERNEL changes only by one hash.
- **Not proven yet:** that the samples are real sound in the format that we ask for (16 bit stereo, 44100 Hz).

**Result (user):** as the runs before, nothing unusual.

**Proven by the logs (var237):**

- **iOS's sound arrives in our device:** 3,256 pieces of 1,024 samples in three stretches, no bad buffer. The loudest sample in each stretch of the log lies between 0x2736 and 0x39f0 (up to 45 % of full scale).
- **The speed is right:** 262,144 samples in 194,780 ticks of the 32,768 Hz timer = 44,100 per second.
- The format is 16 bit: read as floating point, such values could not stay that small.
- The microphone was never asked (0 calls).

**Still open:** "Category crnp is not supported" as before.

## Run 237 (flashed 25 Dec, KERNEL and SYSTEM, started 20:29:32; iOS is heard): iOS's sound to the speaker

- The plug-in mixes both sides to one and gives each piece to our kernel with a call of the graphics service (selector 53, only for `mediaserverd`). No shared memory needed.
- The kernel puts it into a ring of 0.46 s, which two DMA channels play without end, with a list in memory as in Samsung's driver. A thread of its own switches the hardware on (as in Run 231) and off after 1.5 s without data, and wipes what
  was played, so that nothing repeats. Small differences between the clocks are corrected by two samples at a time.
- **Level:** full scale becomes 8,000 of 32,768, the peak of the test beep; the kernel does that, so the plug-in cannot go around it. The volume set by iOS is not used yet.
- `tests/sound_test.c` plays 4 million samples through the ring for each of 13 clock differences, up to 0.2 %.
- Service still 15 minutes, SpringBoard still leaves it alone.
- **Not proven yet:** whether `mediaserverd` may open the graphics service, the DMA list on this chip from our kernel, and that it is heard.

**Result (user):** the sound was quiet but clear. Ringtones and key clicks all worked, nothing unexpected.

**Proven by the user and the logs (var238):**

- **iOS plays sound through the phone's speaker**, for the first time. Milestone 3c is done.
- `mediaserverd` may open the graphics service; no call failed.
- The kernel's ring ran in three stretches (4,460 pieces of 1,024 samples): no piece lost, the lead steady at 0xbe0 to 0xfe0 samples (0.07 to 0.09 s), no clock correction needed. The DMA list works.
- Switching off after 1.5 s without data and on again works: 3 starts, no errors.
- One hole of silence, between two ringtones 0.5 s apart; expected, iOS had stopped the device in between.

**Why it is quiet:** the kernel turns full scale into 8,000 of 32,768, and iOS's loudest sample was 0x3de4 (48 %), so the speaker got at most about 3,900, half of the test beep.

**Not done:** iOS's volume (it asks for -30 dB, which is not applied), sounds from SpringBoard, sound after the first 15 minutes.

## Run 238 (flashed 25 Dec, KERNEL and SYSTEM, started 20:46:39; volume buttons and timer sound work, too quiet): volume, and sound for SpringBoard

- **Volume:** the plug-in applies what iOS sets (dB, -60 to 0; half of the slider seems to be -30). It takes a third of the dB, so half is -10 dB; changes go smoothly over one piece. Mute works too.
- **Level:** full scale from iOS now becomes 16,000 of 32,768 (before: 8,000), still limited in the kernel. Samsung's public settings for this phone (`tiny_hw.xml`) use +6 dB for the speaker by default; we use 0 dB, so the loudest is 12 dB below that. Samsung's table for each volume step (`audio_para`) could not be read, so its real limits are not known.
- **SpringBoard:** `j3mediad` makes a file once the service has run for 10 seconds and removes it 5 seconds before it takes the service away. A thread of its own in SpringBoard then creates `AVSystemController`; only afterwards may SpringBoard use it, so the main thread does not wait for the
  first connection. It is told with `AVSystemController_ServerConnectionDiedNotification`: its own handlers for that sign up again for volume and routes (read in the program). Alert sounds are not skipped any more while the service runs.
- Service still 15 minutes, to see also what SpringBoard does when it goes.
- **Not proven yet:** all of it on the phone; whether SpringBoard stays quick, and whether sounds sent through the system sound service (lock, charging) work in a SpringBoard that started before the service.

**Result (user):** volume works and its display appears, but everything is quiet: low volume can hardly be heard, high volume is quiet. No distortion, no freeze. The timer sound works. No lock click, no sound when the charger is plugged in or out, no volume slider in Control Center. While the buttons for TWRP were held, the Apple logo
came up shortly, then the Lock Screen.

**Proven by the logs (var239):**

- SpringBoard connected 175 s after its start, in 33 ms on its main thread. No error in our kernel's part.
- All 16 steps of the volume arrive, evenly from -60 to 0 dB, so half of the slider is -30 as supposed.
- **The Apple logo was SpringBoard ending itself:** the buttons for TWRP include Home, and holding Home started Voice Control (`SBVoiceControlController handleHomeButtonHeld`), whose view does not exist here ("can't create Siri UI feedback view").
- **No lock click and no charging chime:** by Apple's `SystemSoundRingerSettings.plist` both sound only with the ringer switch on "ring", timers do not ask. This phone has no such switch. That iOS then takes it for "silent" was read in the program, not yet seen on the phone.
- The run lasted about 7 minutes, so what happens when the service is taken away was not tested.

**Not known:** why the slider is missing in Control Center. Apple's code makes it always and does not hide it.

## Run 239 (flashed 25 Dec, KERNEL and SYSTEM, started 21:07:31; louder, still no lock click): louder, lock and charging sounds, sound without end

- **Louder by 9 dB:** iOS's full scale stays full scale (+6 dB), and the speaker's gain goes from step 8 to 9 (+3 dB). Samsung's default is step 10, so the loudest stays 3 dB below that. Samsung's own limits for each volume step are still not known.
- **Ringer:** SpringBoard is always told "ring".
- **Voice Control** by holding Home is skipped.
- **The sound service stays** until the phone is restarted. If it ends by itself, it is not started again and SpringBoard gets no sound any more, as before.
- Control Center's views are written into the log when it opens (twice at most), to find the slider.

**Result (user):** louder, but should still be a bit louder. No lock click, no charging sound. Control Center has only the brightness slider. The Apple logo does not come up any more on the way to TWRP. After plugging in, the battery symbol needs about 6 seconds.

**Proven by the logs (var240):**

- **The explanation with the ringer switch was wrong:** iOS asked for "ring" by itself, before we did anything.
- Voice Control was skipped twice, and SpringBoard did not end.
- One very short sound (6 pieces, 0.14 s) reached our device as pure silence. `VirtualAudio` refused the ringer category (`crng`) 720 times.
- The volume slider exists, but is hidden and has no height. Apple's code hides it when `MPAVRoutingController volumeControlIsAvailable` says no.
- The battery driver looked at the charger every 5 seconds only.

**Found by reading and by running Apple's code on the Mac:** iOS learns its product from `product-id` in the device tree (`/product`, 20 bytes) and looks it up in a table in `libMobileGestalt`. In Apple's file the bytes of each word are the other way round; probably iBoot turns them, and we start without iBoot. So the lookup fails and every
program that asks is told "unknown product". `VirtualAudio` then uses rule set 0; with the right value it uses set 45, which contains the ringer categories.

## Run 240 (flashed 25 Dec, KERNEL and SYSTEM, started 21:28:44; slider and fast charging symbol work, still no lock click): iOS learns that it is an iPhone 4S

- **`product-id` turned the right way.** It is now in the table (checked). This can change many parts of iOS, not only sound: every framework that asks for the product.
- **Charger:** asked every second while the screen is on, every 5 seconds while it is off.
- **Volume slider:** shown while the sound service runs; what iOS says itself goes into the log.
- **Not louder yet:** Apple's rules for this iPhone bring an equalizer and a limiter with their own gain, so the level must be heard first.
- **Not proven yet:** that the lock click and charging sound come back with it, and that `VirtualAudio` accepts our device with the new rules.

**Result (user):** started normally, no app crashed. The volume slider is there and works. The charging symbol changes quickly. Ringtones as loud as before and clear. Still no lock click and no charging sound.

**Proven by the logs (var241):**

- The right product id works: "Category crng is not supported" is gone.
- The new rules bring a new error: they allow the microphone a gain of up to +32 dB, our stand-in microphone says 0 dB at most, and iOS then refuses every route with a microphone (9 times) and takes the next one.
- When the lock button was pressed for the first time (258 s) the sound device ran for 9 pieces of pure silence. Reading SpringBoard's code: that is iOS warming up the sound device (`act!` for sound 1100). The click itself did not come, also not at the three later locks.
- iOS's own rules allow both sounds with the ringer on (`ScreenLocked`, `ConnectedToPower`: "Beep", at 0.48 and 0.63 of full volume). The ringer state is "on".

**Not known yet:** whether SpringBoard asks for the two sounds at all, or whether the sound service refuses them.

## Run 241 (flashed 25 Dec, KERNEL and SYSTEM, started 21:52:26, result pending): who drops the lock click?

- **Microphone gain:** our device says up to +32 dB, so routes with a microphone are accepted. There is still no real microphone behind it, only silence.
- **Louder:** the speaker's own step 10 (+6 dB) in place of 9 (+3 dB). That is the default in Samsung's own settings for this phone.
- **Recorded:** every short sound that SpringBoard asks for, its "Lock Sounds" setting, what iOS's rules say about the lock, key and charger sounds (twice, 30 s and 90 s after the service starts), and volume and mute at each start of the device.
- **Not proven yet:** that the microphone error has anything to do with the missing sounds.
