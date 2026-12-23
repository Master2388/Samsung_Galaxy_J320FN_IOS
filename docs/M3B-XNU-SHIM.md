# M3b — First SC9830 XNU 9.3.5 boot image

> **Historical:** notes from Runs 6 to 24. Addresses and layout may have changed since. Current state: [`MILESTONES.md`](MILESTONES.md) and [`BRINGUP-LOG.md`](BRINGUP-LOG.md).

This milestone boots the user's own iPhone 4S iOS 9.3.5 (`iPhone4,1`, n94,
13G36) kernelcache on the SM-J320FN by patching it at build time and
injecting a SC9830 platform shim, following the proven m0xnu hook layout
(see `docs/XNU-PORTING-PLAN.md` and `docs/M3A-FIRMWARE.md`).

## Build

Requires the decrypted local files in `fw/` (gitignored) from
`tools/ios_fw.py` / `tools/ios_dmg.py`, and `arm-none-eabi-` in `PATH` or
`CROSS=/path/arm-none-eabi-`.

```bash
export CROSS=/path/to/arm-none-eabi-
python3 tools/mkxnu_j3.py            # out/xnu_flat.bin + out/xnu_meta.json
python3 tools/mkxnu_j3_loader.py     # out/xnu-boot.img + out/xnu-boot-odin.tar
# or simply: make xnu
```

Outputs:

* `out/xnu_flat.bin` — 19,345,408-byte flat physical image (kernelcache at
  0x80001000 with shim/patches + fixed DeviceTree + boot_args + shim data)
* `out/xnu_loader.bin` — 16 KiB high-RAM loader (linked at 0x93000000)
* `out/xnu-boot.img` — 8,534,032-byte stock-format boot.img with
  `SEANDROIDENFORCE`; kernel blob fits in the 20 MiB `KERNEL` partition
  (and below the 16 MiB practical limit reported by xnu-j3)
* `out/xnu-boot-odin.tar` — Odin/Heimdall AP tar

## Boot flow

1. SBOOT loads `boot.img` kernel blob (8.5 MiB) to `0x80008000`.
2. Stage1 (first 0x1000 bytes) copies the main loader to `0x93000000`
   (gap between SMEM end 0x87D00000 and modem 0x89600000? actually free
   DRAM above modem carveout) and jumps there with the compressed blob
   pointer.
3. Main loader takes over DISPC0/framebuffer at `0x9eb74000` (same path as
   M1), sets up clocks and GPTIMER0 timer1 (32.768 kHz free-running
   timebase), arms the watchdogs with 300 s margins, inflates the raw
   DEFLATE XNU image (tinf) to staging `0x90000000`, verifies Adler-32,
   copies it to `0x80001000`, turns MMU/caches off and enters XNU at
   `0x800c70c8` with `r0 = boot_args` (`0x8126d000`), SVC mode, IRQs
   masked, stack inside XNU RAM (`0x877e0000`).
4. XNU runs with the shim patched into the n94 kernelcache.

## Kernelcache patches (all verified against our n94 file)

* `KPATCH 0x8027bb8a`: bsd_init IORTC wait 1 ms instead of 30 s.
* `KPATCH 0x8054c5c2`: AppleARMCPU::start don't abort with NULL pmgr
  (single-core bring-up uses boot-arg `cpus=1`).
* m0xnu's first KPATCH (vector page `gPhysBase` offset) is **not** applied:
  it exists for Exynos phys 0x40000000 != virt 0x80000000; SC9830 has
  phys == virt 0x80000000 like the A5, so the original code is correct.
* AMFI boot-arg gate NOP + AMFI loaded_trust_caches init call
  (`exy_amfi_init_tc`, currently NULL — trust cache helper comes later).
* `TIMER_INIT_SITE 0x80388958`: replaced with a call to `exy_timer_init`.
* `TBD_OPS 0x803f5790`: timer callbacks -> `exy_fiq`,
  `exy_get_timebase`, `exy_get_decrementer`, `exy_set_decrementer`.
* Console/time/halt hooks (`HOOKS`): `exy_putc` (serial_putc/taps),
  `exy_cpu_signal`, `exy_tap_conslog`, `exy_gmt_time`/`exy_set_gmt_time`,
  `exy_get_utc_time`/`exy_set_utc_time` (both PE and AppleARMPE),
  `exy_cons_putc`, `exy_halt_restart`.
* Vtable hooks (`VTABLE_HOOKS`): AppleInterruptController readReg/writeReg
  -> `exy_aic_read`/`exy_aic_write` (AIC translated onto GICv2), and
  AppleARMCPU quiesce/start -> no-ops (single core).

## SC9830 shim implementation (`tools/xnushim_j3/`)

* Core `.text` at `0x800c5110` (472 bytes, fits the n94 __TEXT padding):
  `fiq.S` (ARM FIQ handler, `get_timebase`, `get_decrementer`), `taps.S`
  (console taps), `shim.c` (`exy_putc` + 16 KiB early console buffer).
* `.drv` region at `0x81100a48` (VXE kext __text; both VXE personalities
  are renamed to `vxe,disabled` in PRELINK_INFO so it never loads):
  `shim_hw.c` (timer/GIC/watchdog/AIC hooks, 2.4 KiB), `fb.c` +
  `font8x8.c` (framebuffer text console at mapped `0x9eb74000`,
  compiled into `.drv` and called via function pointers by the core shim).
* Timers: GPTIMER0 timer1 (`CNT_RD` inverted, 32.768 kHz, 32-bit wraps
  every ~36 h) is the XNU timebase; timer0 one-shot is the decrementer,
  interrupt SPI 28 -> GIC ID 60 configured as Group 0 priority 0 and
  delivered as FIQ (`GICC_CTLR = 0x0f`, FIQEn). `set_decrementer` clamps
  to [2, 32768] ticks (1 s idle cap) and refreshes all three watchdogs
  every 0.5 s with 120 s margins.
* GICv2 standard (not per-CPU banked): GICD 0x12001000, GICC 0x12002000.
  AIC translation keeps IPIs working; no SPIs are allowed through the
  AIC allow-list yet (the timer is FIQ, framebuffer is direct).
* Framebuffer: loader already runs the M1 DISPC0 OSD takeover; the shim
  maps 0x9eb74000 with `ml_io_map`, clears it, replays early kernel log
  text buffered before `exy_timer_init`, and draws all subsequent kernel
  console text (2x-scaled 8x8 font, 720x1280). XNU's own video console is
  bypassed (`boot_args` video fields zero; `exy_cons_putc` returns after
  our draw).
* RTC/time hooks return a fixed 2016 epoch + uptime; no IORTC driver.
* Panic/halt (`exy_halt_restart`): keeps feeding the watchdog and spins,
  so the panic text stays visible on the panel (force-reboot with the
  power key; no automatic WDT reset loop).
* No root device is configured yet in M3b: after kernel/IOKit init, XNU
  will report that it cannot find a root device / panic. That is expected;
  the M3c step adds the SPRD eMMC-backed md0/md1 (SYSTEM rootfs at LBA
  671744, userdata /private/var at LBA 4947968).

## DeviceTree fixups

Same flattened-DT fixup scheme as m0xnu: clear bit-31 placeholder flags,
rename `secure-root-prefix` / `bus-timeout` / `function-*`, refresh
`chosen` random-seed + CHRP nvram-proxy-data, board-id 8, chip-id 0x8940,
display-scale 2, unique-chip-id; cpu0 timebase/fixed-frequency 32768,
clock 1.5 GHz, bus 200 MHz, memory 400 MHz, peripheral 100 MHz; move the
`arm-io` window to physical 0x70000000 (uart0 -> SC9830 UART1
0x70100000; aic reg maps to 0x70200000 but accesses go through the
hooked readReg/writeReg); pram at 0x94000000; disable all other arm-io
children and top-level buttons/dock/charger/baseband/backlight/sacm.

## First hardware test (Run 6)

Flash the new image to `KERNEL` over USB (keep TWRP in RECOVERY):

```bash
python3 tools/j3flash.py KERNEL out/xnu-boot.img
# or: adb push out/xnu-boot.img /tmp/xnu-boot.img;
#     adb shell "dd if=/tmp/xnu-boot.img of=/dev/block/platform/sdio_emmc/by-name/KERNEL bs=4096"
adb reboot
```

Expected sequence on the panel:

1. Loader screen: `J3XNU SC9830 XNU loader`, flat/comp/adler line,
   `inflating kernel...`, `inflate ok; verifying...`,
   `copying to 0x80001000...`, `jumping to XNU...`.
2. XNU framebuffer console (black background, light text):
   `[j3xnu] SC9830 shim: GICv2+GPTIMER0+fb up`, then XNU kernel/IOKit
   verbose messages from the n94 kernelcache.
3. Expected eventual stop: panic / "no root device" (no root configured
   in M3b). Screen should stay visible because `exy_halt_restart` feeds
   the watchdog.

If the screen stays on `jumping to XNU...` or resets/hangs, note the last
line (loader failure will show a red `LOADER FAILED:` line with the
reason). `tools/j3flash.py` readback verification confirms the image; a
photo of the last screen is enough to debug the next step.

### Run 7 diagnostics (after Run 6 stopped at "jumping to XNU...")

* Entry checkpoint: the first ARM instruction at 0x800c70c8 is patched to
  branch to a stub at 0x80001a20 that writes a yellow band at physical
  framebuffer y=1000..1015 (MMU still off) and resumes at entry+4. Seeing
  the yellow band proves XNU entry executed.
* Native early video console: boot_args Boot_Video is filled with
  `base=0x9eb74000, display=0 (kPETextMode), rowBytes=2880, 720x1280x32`;
  `exy_cons_putc` forwards to the kernel video-console putc 0x800ce3c9
  until our shim framebuffer console is attached, so XNU's own early text
  (including the path jump) should become visible on the panel.
* `exy_timer_init` now maps/attaches the framebuffer and prints
  `[j3xnu] exy_timer_init: fb attached` before touching GIC/timer, so a
  stop inside the hardware init is distinguishable.
* Loader/stage1 explicitly switch to SVC mode before running.
* Expected: loader screen → yellow band at entry → XNU early text (or at
  least yellow band if XNU dies before video console).

### Run 8 diagnostics (after the yellow band appeared in Run 7)

* XNU `_start` page-table build now adds a 1 MiB identity section mapping
  for VA=PA 0x9eb00000 (framebuffer 0x9eb74000) using kernel section
  attributes (r6 = 0x10402, strongly ordered/uncached). The shim can
  therefore draw to the panel directly after MMU enable, without
  `ml_io_map`.
* `exy_putc` attaches the framebuffer console at 0x9eb74000 on the first
  kernel print; `exy_timer_init` prints entry and map-return addresses
  for gicd/gicc/gpt0 before touching GIC/timer registers.
* Checkpoint bars show early progress: y=1022 green = `_start` done /
  entering arm_init; y=1038 blue = arm_init first call; y=1054 cyan =
  call to 0x80388280; y=1070 magenta = call to 0x80388134; y=1086 dark
  green = returned from 0x80388134; y=1102 orange, y=1118 white,
  y=1134 purple, y=1150 red, y=1166 teal, y=1182 violet = specific
  property-lookup / ml_io_map calls inside 0x80388280 and 0x80388134.

### Run 9 diagnostics (r1 fix + `_start` stage checkpoints)

Run 8 showed no new bars because the entry stub restored boot_args into
r1; `_start` tests r1 at 0x800c7430 and, when non-zero, branches through
a zero literal at 0x800c7440 to address 0. The stub now zeroes r1 after
restoring registers, and `_start` has its own stage bars:

* y=700 red: after pointer setup (0x800c70d8 cpsid if)
* y=720 orange: page tables zeroed (0x800c7208)
* y=740 yellow: section mappings + FB mapping done (0x800c72b8)
* y=760 green: high vectors mapped, before cache clean (0x800c7340)
* y=780 cyan: cache clean/invalidate finished (0x800c7360)
* y=800 blue: CPACR/ISB done, before CP15 c15 accesses (0x800c7394)
* y=820 magenta: CP15 c15 accesses done (0x800c73b8)
* y=840 white: MMU + caches enabled (0x800c741c)
* y=1022 green: entering arm_init (0x800c7480)

### Run 11 loader I-cache

Run 10's progress bar reached ~45% then crawled, proving tinf works but
uncached execution is very slow. Run 11 enables an identity MMU map with
I-cache only (`cpu_mmu_init_icache_only`, SCTLR.M|I, D-cache off) so the
inflation loop is fetched from I-cache and data writes remain direct to
DRAM (no D-cache cleanup needed before `loader_jump`).

### Run 12: Cortex-A7 CP15 skip

Run 11 reached `_start` checkpoints through ep_cpacr (y=800) and stopped
at 0x800c7398 (no ep_c15 y=820). That code accesses Cortex-A9
implementation-defined CP15 c15,c0,{0,1} power-control/diagnostic
registers, which fault on Cortex-A7. `mkxnu_j3.py` branches from
0x800c7398 directly to 0x800c73b8 (`mrs fp, CPSR`), skipping the writes.

### Run 13 diagnostics

Run 12 reached ep_c15 magenta (y=820) but no ep_mmu (y=840). Two changes:
the framebuffer + persistent RAM log mappings now use C/B=11 (attribute
index 3, PRRR TR3=0 => uncached), because with XNU's TEX remap the
original r6=0x10402 descriptor was Normal Write-Back cacheable and
post-MMU bar/console writes were staying in D-cache; and finer bars
(y=360..480) cover msr CPSR_x, TLBIALL/ICIALLU, DACR, PRRR, NMRR, SCTLR
read and pre-SCTLR-write. The shim also mirrors console output into the
persistent J3LG RAM log at 0x9ff00000 (see `tools/j3log.py`).

### Run 14: high-vector exception decoder

Run 13 reached the pre-SCTLR-write bar (`y=480` white) but not `ep_mmu`
(`y=840`), isolating the failure to the SCTLR write at 0x800c7410 that
enables MMU/caches or the following translated fetch. `exc_handler.S` is
installed at 0x81273000 (high-vector page) to catch any undef/prefetch/
data abort: it clears the panel, draws a red vector bar at y=40+vec*12,
green bit blocks for (vec<<28)|status at y=300 and cyan bit blocks for
FAR/LR at y=340 (bit0 left, 20 px pitch). Run 15 keeps MMU enabled in
the handler (Run 14 disabled it while running at 0xffff0000, hanging on
the next physical fetch at 0xffff0xxx) and draws through the uncached
FB VA 0x9eb74000.

### Run 16: full framebuffer mapping

Run 15 showed the handler was running but its clear loop only cleared
rows 0..198 before faulting: the entry patch mapped only the 1 MiB
section 0x9eb00000 while the 3.5 MiB framebuffer spans 0x9eb74000..
0x9eef8000. Thus the post-MMU ep_mmu bar at y=840 faulted on unmapped
memory even though MMU/cache enable had worked. Run 16 maps 0x9eb,
0x9ec, 0x9ed and 0x9ee sections (plus RAM log 0x9ff).

### Run 17: row-bar exception readout

Run 16's exception page ran and cleared the panel, proving MMU/cache
enable succeeded, but decoding its 2D bit-block grid from the tilted
photo was ambiguous. Run 17 switches to full-width horizontal bars: 3
magenta calibration bars (y=10,610,1240), red vector bar (y=40+vec*12),
32 green rows for word0 (y=150+i*12) and 32 cyan rows for word1
(y=640+i*12), height 6 rows each. Decode only needs vertical positions.

### Run 18: second Cortex-A9 CP15 c15 site

Run 17 decoded to vec=1 (undefined instruction), word0=0x1ead0001,
word1=0x800be31a → Thumb-2 instruction at 0x800be318 reading
CP15 c15,c0,1 (Cortex-A9 Diagnostic Register). Run 18 NOPs the three
instructions at 0x800be318..0x800be323.

### Run 19: shim out of non-executable prelink text

Run 18 decoded vec=3 (prefetch abort), IFSR=0x0f (permission fault),
IFAR=0x81100f18 (start of `exy_timer_init` in .drv / __PRELINK_TEXT).
XNU reached the timer-init hook but its pmap marks prelinked kext text
non-executable. Run 19 links the whole shim (core + fb/font + hw) into
the kernel __TEXT padding at 0x800c5110 (3470 bytes), makes the RAM log
a power-of-two 128 KiB ring (no libgcc helper left in .drv).

### Run 20: identity-mapped peripherals instead of ml_io_map

Run 19 decoded vec=4 data abort, DFSR=0x80f (write permission fault),
FAR=0xC9C0D000 = `ml_io_map(GICD_PA)` return value, faulting on the
first GICD write. Run 20 adds uncached identity 1 MiB section mappings
for GIC (0x12000000), GPTIMER0/ADI (0x40000000), AP WDT (0x40200000)
and CA7 WDT (0x40300000) in the entry table and uses those physical
addresses directly in the shim.

### Run 21: add LR to exception readout

Run 20 still faulted with vec=4, DFSR=0x80f, FAR=0xC9B3D000 — another
early ml_io_map'd VA written by XNU itself. Exception page now also
encodes word2 = exception LR as yellow rows at y=710+i*8, with tighter
8-row bit pitch (height 4) and calibration bars at y=10,680,1240.

### Run 22: caller LR for bzero fault

Run 21 decoded Abort LR=0x800c97b4 => faulting `stmia ip!` in `bzero`/
`memset` (0x800c9748) writing at VA 0xC9B3D000. Run 22 saves SVC-mode
LR instead (briefly switches to SVC mode), giving the caller of
memset/bzero in word2.

### Run 23: restore XNU vectors

Run 22 decoded SVC LR=0x8030fb09 (caller at 0x8030fb04 `blx bzero`),
and the user saw real XNU console logs before the diagnostic screen.
The fault is a legitimate kernel zero-fill/lazy mapping fault during
allocation that XNU's own data-abort handler resolves; our diagnostic
vector override was intercepting and halting it. Run 23 removes the
high-vector page override (0x803e6000 stays 0x800c5000) while keeping
the shim console and RAM log.

### Run 24: clean console, SPI target, timer heartbeat

Run 23 reached AppleInterruptController::start and AppleS5L8940XIO
start (corecrypto POST passed, AppleKeyStore starting) then stopped
with the screen static. Suspect timer SPI/FIQ routing:
- zero Boot_Video in boot_args so only the shim fbcon draws;
- set GICD_ITARGETSR[60]=1 (CPU0) for the GPTIMER0 SPI;
- draw a moving 4x4 green heartbeat block at FB row 1268 from
  exy_set_decrementer to verify XNU timer ticks are firing.

### Run 10 loader progress

The loader now draws a gray/green progress bar at the bottom of the
panel (x=60..660, y=1220..1252) during `inflating kernel...`, updated
every 256 KiB of inflated output, and feeds the watchdogs about every
1 MiB. If the bar stops moving before full width, report roughly how far
it got; if it fills completely and then prints `inflate ok; verifying...`,
the inflate stage is healthy and the next bars/console text show where
XNU gets.
