# M3a — iPhone 4S iOS 9.3.5 (13G36) firmware extraction and analysis

The user supplied `iPhone4,1_9.3.5_13G36_Restore.ipsw`
(sha256 `4526382a9d689140932060d55e6a396720256403c84eeed2bfc6d17b45b2e708`,
1.5 GB). Nothing extracted from it is committed: `*.ipsw` and `fw/` are in
`.gitignore`, and keys live only in local `fw/keys.json`.

## Tools added (repo-safe, no Apple data or keys inside)

* `tools/ios_fw.py` — IMG3 DATA decryption (AES-256-CBC for 13G36) and
  Apple Okumura LZSS unpack of the `complzss` kernelcache.
* `tools/ios_dmg.py` — Apple `encrcdsa` v2 DMG decryption (36-byte master
  key = 16-byte AES-128 key + 20-byte HMAC-SHA1 key; per-block IV =
  HMAC-SHA1(hmackey, BE block number)[:16]); uses CommonCrypto via ctypes
  on macOS or `cryptography` elsewhere.
* `tools/dt.py` — Apple flattened DeviceTree dumper.
* `tools/xnu_info.py` — 32-bit ARM Mach-O/kernelcache analyser (segments,
  sections, entry, UUID, symbols, string VAs, prelinked kext plist).

Local `fw/` outputs (gitignored):

| File | Size | Result |
|---|---:|---|
| `kernelcache.n94.macho` | 18,931,712 B | 32-bit ARM Mach-O (`arm_v7`), UUID `955C1A97-D83F-37E0-A8E6-77BC374BADED`, Darwin 15.6.0 `xnu-3248.61.1~1/RELEASE_ARM_S5L8940X`, entry `0x800c70c8` |
| `DeviceTree.n94ap.bin` | 83,156 B | Apple flattened DT (`N94AP` / `iPhone4,1` / `AppleARM`), 1471-line dump in local `fw/devicetree.txt` |
| `rootfs.hfsx` | 2,113,417,216 B | HFSX v5, 4 KiB blocks, 515,971 blocks (2015 MiB), extracted from the APM image (`Apple_HFSX` at offset 32768); fits `SYSTEM` (2 GiB = 2,147,483,648 B) with ~32 MiB spare |

The root filesystem inside the IPSW (`058-48374-036.dmg`,
`encrcdsa` v2, 1,547,534,152 B) decrypts to a compressed UDZO DMG, which
`hdiutil convert -format UDRW` expands to an Apple partition map image
(`Apple_HFSX` partition), then the raw HFSX partition is copied out.

## Kernelcache map (matches m0xnu/xnu-j3 n94)

```
__TEXT           vm 0x80001000  fileoff 0x00000000  filesize 0x3e5000
  __text         0x80002000 size 0x391478
  __const        0x80393480
  __cstring      0x803a943c size 0x3c836
__DATA           vm 0x803e6000  fileoff 0x3e5000
__KLD            vm 0x8045c000  fileoff 0x412000
__LAST           vm 0x8045e000  fileoff 0x414000
__PRELINK_TEXT   vm 0x804b7000  fileoff 0x46d000  filesize 0xcf5000
__PRELINK_INFO   vm 0x811ac000  fileoff 0x1162000 filesize 0xab48b
__LINKEDIT       vm 0x8045f000  fileoff 0x415000  filesize 0x575c0
entry            0x800c70c8
```

Notable addresses/symbols from `xnu_info.py`:

* `Darwin Kernel Version` string VA `0x803a92c8`.
* `"AppleKeyStore starting"` string VA `0x80fb70a2` (file `0xf6d0a2`) —
  **identical to xnu-j3's README address**, so their AppleKeyStore trace
  notes apply directly to this exact kernelcache.
* Exported symbols include `_printf = 0x80028760` (the Thumb logger the
  m0xnu-style shim calls at `0x80028761`), `_buf_map = 0x800dad00`
  (Thumb call `0x800dad01`), `_panic = 0x80020ec0`, `_PE_enter_debugger =
  0x8038804c`.
* m0xnu's shim calls some local (non-exported) Thumb functions by address
  (e.g. `ml_io_map 0x800c0bf5`, `cpu_signal_handler 0x800bd86d`); those
  are not in the 4332-entry symbol table and must be verified by
  disassembly against our exact kernelcache before reuse.

## Device tree summary

Apple flattened DT, all values zeroed/placeholder like the stock
iBoot-generated template. Root: `compatible = N94AP|iPhone4,1|AppleARM`,
`secure-root-prefix = md`. Nodes include `chosen` (display-scale,
board-id, chip-id 0x8940, nvram-proxy-data, random-seed), `cpus` (cpu0..1
`ARM,cortex-a9|ARM,v7` with function-* phandles), `arm-io` (aic, gpio,
pmgr, wdt, pl310, flash-controller0, uart0/1/3/5, i2c0..2, usb-complex,
clcd, mipi-dsim, rgbout, sgx, dart, scaler/jpeg/vxe/vxd, isp, ...),
`buttons`, `dock`, `charger`, `baseband`, etc.

For SC9830 the DT fixup plan mirrors m0xnu's `dt_fixup()`: disable every
`arm-io` child except the nodes we back in the shim, rename
`secure-root-prefix`/`bus-timeout`/`function-*` properties, fill
`chosen` (random-seed, nvram-proxy-data, board-id 8, chip-id 0x8940,
display-scale), and set CPU timebase/frequency to SC9830 values. Our
GICv2/GPTIMER0/DISPC0/eMMC backends replace the Exynos AIC/MCT/FIMD/
dw_mmc hooks in the M3b shim.

## Next: M3b

1. Port the proven n94 patch sites from m0xnu `mkxnu.py` (entry/trampoline,
   `tbd_ops` timer pointers, AMFI trust-cache gate, `libkern` hooks) and
   replace all Exynos hardware accesses with SC9830 equivalents:
   - GPTIMER0 timer1 as 64-bit timebase (32.768 kHz), timer0/GIC ID 60 as
     decrementer FIQ/IRQ, GICv2 distributor/CPU at 0x12001000/0x12002000;
   - DISPC0 OSD framebuffer backend for the HUD (reuse M1 `dispc.c`
     logic in bare-metal form) and panic/exception screen;
   - watchdog feeding via our M1 chip/AP/CA7 driver;
   - eMMC block device serving `SYSTEM` (rootfs at LBA 671744,
     2,113,417,216 B HFSX) and `userdata` (`/private/var`, LBA 4947968).
2. Build a flat kernel image/trampoline within the 20 MiB KERNEL partition
   (m0xnu layout: kernel segments at 0x80001000 + DT + boot_args + shim +
   stub; physical = virtual on SC9830, so no Exynos 0x40000000 relocation
   is needed).
3. First target: XNU banner/kext log on the AMOLED via our framebuffer
   console, watchdog kept fed, panic dump visible; then pass AppleKeyStore
   (xnu-j3's stall) and mount the HFSX rootfs.
