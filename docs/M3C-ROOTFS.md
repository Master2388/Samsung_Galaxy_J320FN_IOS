# M3c — eMMC-backed rootfs (`md0`) and `/private/var` (`md1`)

> **Historical:** notes from Runs 25 and 26. Current state: [`MILESTONES.md`](MILESTONES.md) and [`BRINGUP-LOG.md`](BRINGUP-LOG.md).

M3b ended with XNU alive in IOKit waiting for an `IOMedia` with
`Content=Apple_HFS`.  M3c adds the SC9830 internal-eMMC block backend so
root filesystem mounted from GPT `SYSTEM` and `/private/var` from GPT
`userdata` (all internal eMMC, no microSD).

## Kernel/shim changes (Run 25)

* `tools/xnushim_j3/emmc.c` (linked in `.drv` at `0x81100a48`, where XNU
  has prelinked-kext text executable by root-I/O time):
  - polled SPRD `sdhost-3.0` driver at `0x20600000` (same register sequence
    validated in M2), 400 kHz identify then 24 MHz SDR12;
  - SDMA bounce window at `0x9fe00000` (1 MiB section mapped uncached by
    the entry-page-table stub), chunks up to 64 sectors;
  - CMD17/18 reads and CMD24/25 writes with CMD12 stop and CMD13
    ready polling;
  - replaces `mdevbdevsw.d_strategy` (`0x80404908 -> 0x800d4461`) with
    `exy_md_strategy`:
    - `md0` read-only on GPT `SYSTEM` LBA 671744, size 0x7ffff000
      (announced as `/chosen/memory-map/RAMDisk` in the fixed DT);
    - `md1` read-write on GPT `userdata` LBA 4947968, first 1 GiB
      (`exy_var_sectors = 1<<21`), created via `devfs_make_node` on the
      first I/O (after `IOFindBSDRoot` created `md0`);
    - XNU `IOLock`/`lck_mtx` serialize I/O while IRQ/FIQ stay enabled
      (GPTIMER0 FIQ keeps feeding the watchdogs during transfers).
* `tools/mkxnu_j3.py`:
  - adds uncached identity sections for `0x20600000`, `0x20e00000`,
    `0x21500000` (eMMC controller / AHB gate / APBCKG clock mux) and
    `0x9fe00000` (SDMA scratch);
  - patches DT `memory-map/MemoryMapReserved-0` to `RAMDisk`;
  - patches `mdevbdevsw.d_strategy` slot to `exy_md_strategy`;
  - writes `exy_emmc_lba=671744`, `exy_var_lba=4947968`,
    `exy_var_sectors=0x200000`;
  - `--emmc-root --emmc-var` (default in `make xnu`) appends `rd=md0`
    to the kernel command line.
* First few root I/O reads and any eMMC failure are printed on the panel
  console (mirrored into the RAM log), e.g.
  `[j3xnu] eMMC CID 'QN16BB'`, `[j3xnu] eMMC ready sectors=15269888`,
  `[j3xnu] md0 rd lba=671744+ n=4096`.

## Host images to flash

1. **Rootfs** — `fw/rootfs.hfsx` (2,113,417,216 B, HFSX) written at offset
   0 of GPT `SYSTEM` (LBA 671744, 2 GiB):
   ```bash
   python3 tools/j3flash.py SYSTEM fw/rootfs.hfsx
   ```
2. **`/private/var`** — `out/var.img` (1 GiB HFS+ volume, created with
   macOS `newfs_hfs`) written at offset 0 of GPT `userdata` (LBA 4947968):
   ```bash
   python3 tools/j3flash.py userdata out/var.img
   ```
   The kernel only uses the first 1 GiB of `userdata`
   (`EMMC_VAR_SECTORS=1<<21`), so flashing 1 GiB is sufficient and leaves
   the rest of the partition untouched.

Both commands require TWRP with `adb devices` showing it, stream the image
over USB (`adb shell dd`), verify head/tail readback, and never touch
bootloader/EFS/modem partitions.  `KERNEL` is updated separately with the
new `out/xnu-boot.img`:

```bash
python3 tools/j3flash.py KERNEL out/xnu-boot.img
adb reboot
```

## Expected first M3c run (Run 25)

After the M3b IOKit logs (`AppleFSCompressionTypeZlib`, L2TP/PPTP init),
the panel should show:

1. `[j3xnu] eMMC CID '...'` and `[j3xnu] eMMC ready sectors=15269888`;
2. several `[j3xnu] md0 rd lba=671744+ n=...` breadcrumbs (first 6 I/Os);
3. HFS+/HFSX mount messages and `/sbin/launchd` start lines from XNU;
4. possibly md1 probed/created and `/private/var` mount attempts.

If the driver fails, the panel prints
`[j3xnu] eMMC init failed rc=N err=0x...` or
`[j3xnu] eMMC read/write fail err=...` or
`[j3xnu] md I/O error lba=... count=... minor=... err=...`.

## Run 25 result / Run 26 fixes

Run 25 reached `BSD root: md0, major 2, minor 0` and initialised the
eMMC (`CID 'QN16BB'`), then panicked on `strex r1, r1, [r2]` in the
IOLock creation spinlock (Rd == Rt is unpredictable on Cortex-A7) and
reported `sectors=0` because CMD8 had been sent as CMD17.
Run 26 gives STREX distinct registers and passes the real command index
through `sdhost_xfer`, so CMD8 reads EXT_CSD properly.
