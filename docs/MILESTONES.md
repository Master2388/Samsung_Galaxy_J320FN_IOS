# Milestones and roadmap

The end goal is 32-bit iOS 9.3.5 (iPhone 4S `iPhone4,1`, `13G36` XNU
kernelcache and HFS+ rootfs) on the SM-J320FN: XNU → launchd →
backboardd → SpringBoard/Lock Screen.

Each milestone has a concrete, observable result on the device, because
there is no UART cable. "Done" means seen on the device (photo/screenshot
or dumped RAM log), not "compiled".

## M0 — Hardware analysis and build tooling (done)

* `docs/HARDWARE.md` with sourced SC9830 addresses/IRQs/clocks/boot layout.
* `tools/mkbootimg.py` builds a stock-compatible J320FN `boot.img` +
  Odin tar, verified against the stock header fields.
* `tools/check_image.py`, `tools/j3log.py`, unit tests.
* Arm GNU arm-none-eabi cross build of a freestanding ARMv7 payload.

## M1 — On-panel diagnostic payload (**validated on SM-J320FN, Run 2**)

`j3boot m1-diag` occupies the kernel slot of `boot.img` and:

* prints on the AMOLED via the bootloader's scanout at 0x9eb74000, before
  doing any risky hardware setup;
* sets up an identity MMU map, caches, GICv2, GPTIMER0 100 Hz IRQ,
  the chip/AP/CA7 watchdogs, and the DISPC0 OSD layer;
* mirrors every line into a persistent RAM ring at 0x9ff00000;
* reports an exception/abort on screen and keeps the watchdog fed so the
  dump stays readable;
* draws a 7-colour calibration strip and a moving heartbeat bar driven by
  the timer interrupt.

**Validation checklist on the device (Run 2, 2026-12-19):**

1. Screen showed `J3BOOT m1-diag - SM-J320FN` and all diagnostic lines — PASS.
2. `timer: 20ms wait -> 20019 us` — PASS.
3. `irq=` grew to 5495 by t=55 s (~100 Hz), heartbeat bar moved — PASS.
4. Colour strip initially had R/B exchanged (OSD bit 15); fixed to
   `OSD_CTRL=0x35`.
5. `post osd=00008035 base=9eb74000` appeared and screen survived the
   takeover — PASS.

See `docs/BRINGUP-LOG.md` for the full Run 1/Run 2 logs.

Open risks listed before the first hardware run (all settled since):
bootloader kernel load address (stock offset vs 0x80008000 packaging),
panel left enabled at hand-off, DISPC OSD format/clock mux writes, GIC
group/security state, ADI chip-watchdog feed. See `docs/DEBUG-WITHOUT-UART.md`
for the failure/troubleshooting table.

## M1b — Cold display init and full display driver

Only needed if the bootloader does not leave the panel lit (or for
suspend/resume):

* port SPRD DSI 1.21a host + D-PHY init and the S6E8AA5X01 init sequence
  from `drivers/video/sprdfb` (4 lanes, 500 MHz PHY, video mode);
* panel reset GPIO 50 and `vddkpled` rail sequencing;
* validate DISPC DPI timing register encodings against live reads;
* double buffering + VSYNC interrupt (GIC 78) for tearing-free updates.

## M2 — Storage and filesystem bring-up (**done: reads Run 3, writes Run 5**)

Done on device: SPRD `sdhost-3.0` host init (clk_emmc/AHB gate, reset,
delays, 400 kHz ID clock → 24 MHz SDR12), CMD0/1/2/3/9/7/16/8(EXT_CSD)/13,
CID/CSD, 15,269,888-sector eMMC, EXT_CSD rev 7, MBR + full 27-entry GPT
printed (real LBAs in `docs/HARDWARE.md` §6). CMD17 single-block and
CMD18+CMD12 multi-block reads verified; `KERNEL` header (ANDROID! ksize
20488) and `SYSTEM` ext4 superblock (magic ef53, 524288×4096 = 2 GiB)
read back correctly at 24 MHz.

* Run 5 validated CMD24 single-block write + non-destructive save /
  write / verify / restore on `CACHE` last sector (`CACHE wr=1 rd=1 PASS
  lba=671743` / `CACHE restore PASS`).
* Host tooling for rootfs work: `tools/j3ptable.py`, `tools/j3flash.py`
  (USB streaming with protected-partition refusal and readback verify),
  `docs/ROOTFS-LAYOUT.md`, `docs/XNU-PORTING-PLAN.md`.

Later:
* 8-line bus since Run 146.
* Rootfs storage layout (internal eMMC only, no microSD): HFS+ rootfs in
  `SYSTEM` (2 GiB, LBA 671744, 4,194,304 sectors) and `/private/var` in
  `userdata` (~4.91 GiB, LBA 4947968), with `CACHE` (200 MiB) as scratch and
  `KERNEL` (20 MiB, LBA 159744) for the boot image. Install iOS 9.3.5
  userland via TWRP `/tmp`+`adb` or Odin; never touch SBOOT/SBOOT2/efs/
  prodnv/PARAM.
* The microSD controller `sdio_sd` is never used (damaged slot).

## M3 — XNU boots on SC9830

* **M3a done**: user supplied `iPhone4,1_9.3.5_13G36_Restore.ipsw`;
  `tools/ios_fw.py` + `tools/ios_dmg.py` decrypt it locally (fw/ is
  gitignored) to `kernelcache.n94.macho`, `DeviceTree.n94ap.bin`, and
  `rootfs.hfsx` (2015 MiB HFSX v5, fits SYSTEM 2 GiB). Analysis and
  addresses are in `docs/M3A-FIRMWARE.md`; `"AppleKeyStore starting"` VA
  matches xnu-j3 (`0x80fb70a2`).
* **M3b done (Run 24)**: patched iPhone4,1 9.3.5 kernelcache + SC9830
  shim boots XNU on SM-J320FN: framebuffer console, GICv2/GPTIMER0 FIQ
  timer ticks (moving heartbeat), watchdog feeding, corecrypto POST,
  AppleKeyStore, AppleInterruptController, AppleS5L8940XIO and
  AppleFSCompression kexts all run; kernel then waits for the
  `IOMedia ... Apple_HFS` root device (not configured yet).
* **M3c done (Run 26)**: SPRD eMMC md0 rootfs (SYSTEM HFSX) + md1
  /private/var (userdata) mounted; XNU reaches launchd (~2 min of logs).
* **M3d done (Run 149)**, started in Run 27: HorizonSetup helper + AMFI trust cache +
  rootfs fstab `/dev/md0`/`/dev/md1`, then keybag, display and launchd work
  (`docs/M3D-USERSPACE.md`, `docs/BRINGUP-LOG.md`).

## M4 — Platform drivers and userspace hand-off (**done, Run 154**)

The "Done" line below is met. Touch and buttons reach iOS through a small helper (`j3touchd`) instead of an
IOKit HID driver. The power button switches the screen off and on (Run 160). The panel sleeps while it is off (Run 218). Left over: processor sleep.

* `IOMobileFramebuffer`/`AppleMobileCLCD` equivalent backed by DISPC0 OSD
  (swap = update base/trigger), so backboardd can present frames.
* Storage block device for HFS+ root + /private/var; IOKit HID bridge for
  IST3038C touch, Coreriver touch keys, keypad volume/power keys.
* Code-sign/trust-cache the small userspace helpers (m0xnu `HorizonSetup`
  style) that initialise iOS 9 on non-Apple hardware.
* Done: launchd, backboardd, Lock Screen visible; touch works.

## M5 — SpringBoard and daily usability (**in progress**)

Working: Home Screen and several apps, starting from eMMC without a host, two CPU cores (Run 152), battery level
(reading only, Run 155), the phone's own clock (Run 159), flashlight and screen off and on (Run 160), 4.9 GB of storage
(Run 161), Control Center (Run 163), wallpaper (Run 167), the app switcher (Run 172), stopwatch and timers (Run 177),
apps that use OpenGL on the graphics chip (Runs 178 to 186), Settings > About (Run 198), web pages in Safari over a lasting Wi-Fi connection (Run 206), and Maps with streets, names and Satellite (Run 215).

* Mali-400 MP2 GPU driver + Mesa Lima GLES bundle (adapt m0xnu's Mali-400
  MP4 work: PP count 2 vs 4, same job/MMU architecture). **iOS puts its screen together with it since Run 162**, at up
  to 384 MHz (Run 163), with about 35 to 50 pictures a second in use (Run 171). Apps with
  OpenGL use it as well: Maps (Run 178) and a test cube at 56 pictures a second (Run 184), without stripes or flicker
  (Runs 185, 186). Left over: ordinary apps and the Home Screen draw their own parts with the CPU, and all apps share one
  set of graphics memory tables, so they are not yet protected from each other there.
* Wi-Fi (Spreadtrum SC2331 over SDIO, details in `WIFI.md`):

  | Step | State |
  |---|---|
  | iOS's kernel starts the chip and its firmware with our own driver | done (Run 189) |
  | The chip finds networks | done (Run 193) |
  | Settings lists them, the switch works | done (Run 196) |
  | Passwords are saved | done (Run 200) |
  | Connecting to a WPA2 network, leaving it, "incorrect password" | done (Run 202) |
  | iOS's own data, IP address | done (Run 203) |
  | Names (`mDNSResponder`) and `networkd`; Weather and Stocks load data | done (Run 204) |
  | Tick and address in Settings, Safari opens web pages | done (Run 205) |
  | Connection that lasts with much data | done (Run 206) |
  | Map tiles: Maps draws streets, the graphics driver lets shaders read the picture | **done (Run 215)**: world view, streets and names load; iOS had thrown tiles away because the server no longer puts a checksum behind their files of names |
  | Satellite in Maps: the work of the iPhone's JPEG and scaler chips in software | **done (Run 215)**; 3D buildings untested; Maps gets 168 MB of graphics memory since Run 216 |
  | Graphics chip restarts itself after a hang (Run 208: opening a place in Maps froze the screen) | place pages are drawn without a failed job (Run 211); the restart itself was never needed |
  | Wi-Fi without lost packets | first run without losses (Run 208), a longer test is still to come |
  | Map tiles appear quickly | done (Run 216): nine files at once instead of three |

* Sound (Spreadtrum codec over ADI), charging control (SM5701; the phone charges by itself), sensors, saving time changes
  to the clock.
* Faster app opening (mostly the programs' own work on the CPU), automatic lock, choosing a wallpaper in Settings (crashes).
* **Done (Run 198):** Settings > General > About with Wi-Fi address, serial number and model name. All three are read or
  set on the phone itself; the real address and serial number never go into this repository.
* Done: Home Screen, apps, stable boot from eMMC without a host.

### Order of work (24 December 2026)

Things that share hardware or iOS services are done together. Risky parts still go into a build one at a time, so that a fault can be traced.

| Batch | Contents |
|---|---|
| 1. Maps and graphics | **done (Run 216)**: streets, names, place pages, Satellite (Run 215), quicker tiles, more graphics memory for Maps, no stretched icons, Wi-Fi strength in the status bar |
| 2. Power (**now**) | real screen sleep (**done, Run 218**); brightness slider (**done, Run 220**); automatic lock; **processor sleep** (measured in Run 221: 265 mA with the screen off, 217 mA without Wi-Fi; **idle cores rest with the screen off since Run 223: 225 mA, 176 mA without Wi-Fi**; with the screen on too since Run 224; timers of iOS no longer go off late since Run 225, during start-up too since Run 226 (swiping is much smoother); Wi-Fi is up about a minute earlier since Run 227; next: Wi-Fi power saving (Run 228); the phone switched itself off because the battery was empty (proven, down to 2.7 V), so a proper shut-down before that comes with Run 229 (built, not tested); Wi-Fi was lost after 37 minutes with the screen off and did not come back, processor speed, unused modem parts); then charging control (in a run of its own, reading only at first), together with the battery percentage in the status bar, which does not show even when it is switched on in Settings |
| 3. Sound and vibration (in progress: iOS plays ringtones and key clicks through the speaker since Run 237, as a test of 15 minutes; the motor works from our kernel since Run 230; see `docs/SOUND.md`) | vibration, speaker, headphones, volume buttons, alarm sounds, microphone; the Music app, which waits for the sound and media services today |
| 4. Sensors and GPS | turning the screen with the phone, screen off at the ear, own position in Maps |
| 5. Speed | faster storage, cores 3 and 4, smoother scrolling, quicker opening of apps |
| 6. App fixes | choosing a wallpaper in Settings, Notes at the iCloud sign-in, apps with black bars, Wi-Fi networks without a password, saving time changes to the clock, separate graphics memory tables for each app |
| Later | the rest of M6 |

Batches 2 to 6 are what is left of M5 (GPS and the four cores are described under M6).

## M6 — Camera, mobile network and the remaining hardware (**future plans, not started**)

Starts after M5, except for the parts with a batch number, which come earlier (see the order of work above): graphics, Wi-Fi and sound matter more for daily use, and calls need sound first. The plan
assumes that every goal here can be reached; nothing has been tried on the phone yet.

| Goal | What it needs | Main work |
|---|---|---|
| Camera: photos | drivers for the SC9830 camera interface, both sensors and autofocus; a replacement for Apple's camera driver below `mediaserverd` | iOS expects Apple's own image processor. The Camera app does not finish launching today |
| Camera: video | the above, plus hardware video encoding and decoding | a driver for a second undocumented block |
| Calls, SMS, mobile data | starting the Spreadtrum modem with the phone's own firmware, and a translator between it and iOS's `CommCenter` | the hardest part: iOS only knows Apple's Qualcomm modem protocol. The modem's 67.5 MiB of memory at `0x89600000` is used by iOS today and must be given back |
| GPS (batch 4) | a driver for the separate Broadcom BCM47520, and a way to hand positions to iOS's `locationd` | how the chip is started and what it sends; nothing has been tried |
| Bluetooth | firmware and drivers for the Marlin chip shared with Wi-Fi | the chip and its firmware start since Run 189; Wi-Fi is finished first |
| NFC | a driver for the PN547 chip, and something in iOS that uses it | iOS 9 on the iPhone 4s has no NFC, so reading tags needs our own service and app |
| Cores 3 and 4 (batch 5) | work outside the iOS scheduler, which is built for two cores | finding work that gains from it |
| Sleep, more battery life (batch 2) | cold display start (M1b), power states | waking the screen again |

Rules: never write to `efs`, `prodnv` or the modem partitions, because they hold the phone's identity (IMEI) and radio
calibration; the original IMEI stays as it is; no vendor firmware in this repository. The first
step for each goal is reading only.

Done when: a photo taken in the Camera app is saved and opens in Photos; an SMS and a call work with a normal SIM.

## Explicitly out of scope for now

Other J3 (2016) variants (Exynos 3475, Snapdragon 410, dual-SIM variants
beyond what works automatically), and anything that needs Samsung-signed
bootloader components.

## Out of scope

The port runs iOS 9.3.5 as an iPhone 4s (`iPhone4,1`, A5). What that iPhone and that iOS never had cannot be ported:

| Not possible here | Why |
|---|---|
| Metal | needs an iPhone with an A7 or later, and its driver is made for Apple's graphics chip. The Mali-400 here is of the OpenGL ES 2.0 generation, without compute shaders. iOS draws with OpenGL ES |
| Face ID | came with the iPhone X and iOS 11; needs its camera hardware |
| HEVC video encoding | came with iOS 11 and an A10 or later; the iPhone 4s records H.264 |
| Apple Pay in Wallet | needs Apple's secure chip with keys from the factory, which Apple and the bank check. A working NFC chip does not change that. Passes and tickets in Wallet are a separate matter: not tested |
| Auto-brightness | the SM-J320FN has no light sensor: Samsung's kernel lists only a motion sensor (BMA254) and a proximity sensor (CM36672P). The brightness slider works |

Camera, Bluetooth, mobile network and NFC are not in this list: they are planned for M6. For NFC the aim is reading
and writing tags with our own software; iOS 9 does not let ordinary apps use NFC. An iPhone 6 IPSW would not add any of the above: its system is 64-bit, this processor is 32-bit only.
