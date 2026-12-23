# M3d — minimal LaunchDaemons whitelist + sandbox/IOKit bring-up plan

> **Historical:** the plan and list from Runs 70 to 127. Services enabled later, and the need to allow added services with `tools/iosbin/allow_daemon.py`, are in the log. Current state: [`MILESTONES.md`](MILESTONES.md) and [`BRINGUP-LOG.md`](BRINGUP-LOG.md).

Goal: reach a visible Lock Screen (or at least backboardd owning the display)
on SM-J320FN / iOS 9.3.5 with the fewest moving parts.  Batch-disable
non-essential LaunchDaemons instead of debugging them one by one; add
sandbox/IOKit support only where the kept graphics path actually needs it.

## Recommendation

Yes — the minimal-launchd approach is faster and lower-risk than chasing
mediaserverd/nsurlsessiond/sandbox failures individually.  Stock 9.3.5 has
262 LaunchDaemons, most of which expect cellular, Wi-Fi, audio, camera,
cloud, Store, or GPU hardware that is absent or not yet brought up.  On a
single CPU they also delay and obscure the only chain we need:

`launchd -> notifyd/cfprefsd/distnoted -> backboardd -> SpringBoard -> Lock Screen`

The real critical path after this whitelist is the framebuffer IOKit service;
the whitelist removes the noise so its logs are readable.  All changes below
are reversible file renames or isolated build-time patches.

## Stage 1 — LaunchDaemons whitelist (Run 70; stable baseline Run 79)

The Run 79 minimal graphical boot baseline kept 19 job plists; Run 127 adds
`com.apple.medialibraryd.plist` (20 job plists), plus the non-service
`com.apple.jetsamproperties.N94.plist` data file.
Everything else in `/System/Library/LaunchDaemons` stays renamed
`*.plist.disabled` (242 job plists disabled), including every media/audio daemon.

| Keep | Why |
|---|---|
| `com.apple.SpringBoard.plist` | Lock Screen / SpringBoard UI |
| `com.apple.backboardd.plist` | display, render server, HID/event routing |
| `com.apple.notifyd.plist` | launchd/libsystem notification core |
| `com.apple.cfprefsd.xpc.daemon.plist` | CFPreferences / preferences IPC |
| `com.apple.distnoted.xpc.daemon.plist` | distributed notifications |
| `com.apple.configd.plist` | SystemConfiguration/network-state IPC used by SpringBoard |
| `com.apple.lsd.plist` | LaunchServices / icon / app lookup |
| `com.apple.mobilegestalt.xpc.plist` | MobileGestalt queries |
| `com.apple.mobile.keybagd.plist` | keybag / lock-state daemon |
| `com.apple.mobile.lockdown.plist` | lockdownd; SpringBoard SBLockdownManager/SBUserAgent connect at startup |
| `com.apple.securityd.plist` | Security framework IPC |
| `com.apple.medialibraryd.plist` | Run 127: validates/creates `MediaLibrary.sqlitedb` over `com.apple.medialibraryd.xpc`; enabled with `RunAtLoad` + log redirection |
| `com.apple.containermanagerd.plist` | container path IPC |
| `com.apple.mobile.installd.plist` | app/install metadata |
| `com.apple.assertiond.plist` | process assertions |
| `com.apple.powerd.plist` | power/sleep notifications |
| `com.apple.tccd.plist` | privacy/TCC IPC |
| `com.apple.UIKit.pasteboardd.plist` | UIKit pasteboard IPC |
| `com.apple.TextInput.kbd.plist` | UIKit keyboard service |
| `com.apple.security.swcagent.plist` | on-demand Security/Keychain helper |

The last three are on-demand Mach services (no boot cost unless requested).
`com.apple.purplebuddy.budd.plist.disabled` stays disabled from Run 52.
`mediaserverd` stays permanently disabled for this phase: in Run 77 it
started and then aborted (`Abort trap: 6`), immediately followed by the
launchd `0x5` assertion / host-level `EXC_RESOURCE` stop.

Everything else in `/System/Library/LaunchDaemons` is renamed
`*.plist.disabled`.  That includes the current noisy/failing groups:

* media/audio/camera: `mediaserverd`, `mediaremoted`, `mediaartworkd`,
  `midiserver-ios`, `mediastream.mstreamd`, `cvmsServ`,
  `cvmsCompAgent_armv7`, `assetsd*`, `healthd` (Run 127 exception:
  `medialibraryd` is enabled as above);
* network/telephony/baseband: `CommCenter*`, `BTServer*`, `BlueTool`,
  `DMHelper`, `CallHistorySyncHelper`, `mDNSResponder*`, `networkd*`,
  `ne*`, `misd`, `wifid`, `hostapd`, `wapic`, `racoon`;
* cloud/Store/IM/IDS/accounts/updates: `cloudd`, `bird`, `apsd`,
  `identityservicesd`, `imagent`, `gamed`, `itunes*`, `akd`, `cdpd`,
  `findmy*`, `mobileassetd`, `softwareupdated*`, `OTA*`;
* diagnostics/logs/crash: `logd`, `syslogd`, `ReportCrash*`,
  `hangreporter`, `hangtracerd`, `diagnosticd`, `corecaptured`,
  `crash_mover`, `CrashHousekeeping`, `symptomsd*`, `powerlog*`;
* location/maps/accessories/sync/backup/setup helpers:
  `locationd`, `geod`, `Maps*`, `IAP*`, `backupd`, `fseventsd`,
  `nsurlsessiond`, `nsurlstoraged`, `matd`, `mdt`, `checkpointd`, etc.

### Reversible tooling

`tools/j3launchd.py` applies/restores the whitelist on a mounted rootfs:

```bash
python3 tools/j3launchd.py status  /path/to/mounted/rootfs
python3 tools/j3launchd.py apply   /path/to/mounted/rootfs
python3 tools/j3launchd.py restore /path/to/mounted/rootfs
python3 tools/j3launchd.py enable  /path/to/mounted/rootfs NAME...
python3 tools/j3launchd.py disable /path/to/mounted/rootfs NAME...
```

`restore` restores every `.plist.disabled` except `purplebuddy.budd`
(stock rootfs did not disable it, but our setup requires it disabled).
Keep `com.apple.jetsamproperties.N94.plist` untouched (it is not a job).

Applied locally to `out/rootfs-j3.hfsx` with backup
`out/rootfs-j3-run69.hfsx`; 243 active job plists were renamed (244 total
disabled with purplebuddy).  Sparse diff: 777 4 KiB blocks (~3.2 MiB) in
173 runs.  Test with TWRP:

```bash
python3 tools/j3flash_diff.py SYSTEM out/rootfs-j3-run69.hfsx out/rootfs-j3.hfsx
```

(If a later re-enable hits a service still listed in
`/private/var/db/com.apple.xpc.launchd/disabled.plist`, remove that key or
update HorizonSetup's list when the kernel is next rebuilt.)

## Stage 2 — Sandbox: only after Stage 1 logs

Do not disable sandbox globally and do not touch AMFI/trust-cache checks.
Run Stage 1 first and inspect console/diag for denials involving only the
17 kept processes.  Handle in this order:

1. **Missing Mach service**: if a kept process needs a disabled daemon,
   re-enable that single daemon with `j3launchd.py enable` (or provide the
   IOKit service it is really looking for).
2. **IOKit/path denial caused by missing hardware node**: fix in Stage 3
   (e.g. framebuffer service) or HorizonSetup UID/container dirs; do not
   weaken sandbox for configuration errors.
3. **Only if a kept critical process still fails** on benign resources:
   add a narrow build-time kernel hook that returns allow from the sandbox
   evaluation path only when the current process name matches a documented
   critical whitelist (`backboardd`, `SpringBoard`, `securityd`,
   `keybagd`, `containermanagerd`, `lsd`, `installd`, `cfprefsd`,
   `distnoted`, `notifyd`, `tccd`).  Keep all other processes under their
   stock profiles and make the hook revertible by one patch in
   `tools/mkxnu_j3.py`.  Record every added name in this document.
   Prefer this over patching dyld-shared-cache libraries or `libsandbox`.

If a kept daemon is killed at `execve` with missing user state/home, add
the missing UID/home skeleton directories in HorizonSetup instead of
bypassing sandbox.

## Stage 3 — Smallest useful IOKit stubs (display first)

Current state: `ARM_IO_KEEP = {"aic", "uart0"}` disables the n94 `clcd`,
`mipi-dsim`, `rgbout`, `scaler`, and `backlight` DT nodes; XNU's
`AppleMobileCLCD` / `IOMobileFramebuffer` code exists in the kernelcache
(`IOMobileGraphicsFamily`), but no display service is published.
backboardd logs `Couldn't find framebuffer service` / `Couldn't open
framebuffer service`.

Order of work:

1. **Framebuffer service (only must-have)**:
   * Bring up only the `AppleMobileCLCD`/`IOMobileFramebuffer` path, using
     the existing 0x9eb74000 framebuffer and DISPC0 OSD takeover as the
     backing store.
   * Do not simply re-enable the Exynos `clcd` DT node unmodified: its MMIO
     registers/properties target s5l8940x addresses, not SC9830 DISPC0.
     Expose a minimal node/nub (or keep the node disabled and instantiate
     the service via shim) whose hardware start/swap/lock methods are
     redirected to the shim: swap = set DISPC0 OSD base/trigger; report a
     usable mode (720x1280 natively, or 640x960 with OSD scaling/letterbox
     if UIKit/CA needs the 4S logical size).
   * `IOSurface` already has the system-RAM fallback patches; keep them.
2. **Backlight only if required**: panel is already lit by the bootloader/
   DISPC takeover.  If backboardd stalls waiting for `AppleARMBacklight`,
   add a minimal no-op backlight service/node; do not enable full PMIC
   brightness control yet.
3. **HID only if backboardd refuses to start without it**: the target is a
   minimal/empty `IOHIDEventSystem`/digitizer registration so backboardd
   initialises; real IST3038C touch input is a separate later step after
   the Lock Screen is visible.
4. **Defer GPU/AppleM2Scaler/Mali and audio**: only stub if logs show
   SpringBoard/CoreAnimation cannot draw without them.  Do not block the
   first Lock Screen on GPU bring-up.

## Stage 4 — Targeted assertion bypasses

Only after Stages 1–3, patch specific assertions that abort a kept
critical process on missing nonessential hardware (audio/GPU/sensors).
Each bypass must be tied to the exact call site, documented, and easy to
revert; avoid broad "disable all asserts" patches.

## Success checkpoints

* Stage 1: launchd log no longer floods with mediaserverd/nsurlsessiond
  crash-loop/sandbox messages; backboardd and SpringBoard launch and stay
  alive, leaving their real failure/denial lines visible.
* Stage 2: no sandbox denials for the 17 kept processes (or only documented
  whitelist entries).
* Stage 3: backboardd finds/opens the framebuffer service and no longer
  logs `Couldn't find framebuffer service`; display shows iOS content.
* Stage 4: visible Lock Screen; then wire real touch and re-enable
  services incrementally.

### Run 80 temporary diagnostic job

`tools/com.j3.psdump.plist` is copied into the rootfs as
`com.j3.psdump.plist` for Run 80 only.  It runs `/bin/ps -ax -o
pid,ppid,uid,state,time,command` at boot and every 10 s, appending to
`/var/log/j3ps.log`, to determine whether `backboardd` stays alive and
whether `SpringBoard` is running, blocked, or respawning.  Disable/remove
this job once the Lock Screen is reached; it is not part of the baseline.

Note: new launchd plists must be owned by root:0 with 0644 mode.  Creating
a file directly in the rootfs image from the host gives it the host UID
(501:20) and launchd rejects it; reuse/rename an existing root-owned plist
inode or set the owner inside TWRP.

iOS 9 launchd also checks the `ExecuteAllowed` flag for the job label in
`/System/Library/LaunchDaemons/com.apple.jetsamproperties.N94.plist`
(`Version4/Daemon/Default/<Label>`).  A new diagnostic job label must have
an `ExecuteAllowed: true` entry there or launchd logs `This daemon is not
allowed to execute.` even when the plist is root-owned.

