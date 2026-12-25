#!/usr/bin/env python3
"""Build the SC9830 (SM-J320FN) XNU iOS 9.3.5 kernel flat image.

Patches the user's decrypted iPhone4,1 9.3.5 kernelcache (fw/kernelcache.n94.macho)
using the proven m0xnu hook/patch layout and injects the j3 SC9830 shim
(tools/xnushim_j3).  Output is a flat physical-memory image + metadata used
by tools/mkxnu_j3_loader.py to build boot.img.

No Apple binaries are stored in git; fw/ is gitignored.
"""
import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KERNEL = os.path.join(ROOT, "fw/kernelcache.n94.macho")
DTREE = os.path.join(ROOT, "fw/DeviceTree.n94ap.bin")
SHIM_DIR = os.path.join(ROOT, "tools/xnushim_j3")
CROSS = os.environ.get("CROSS", "arm-none-eabi-")
CC = CROSS + "gcc"
OBJCOPY = CROSS + "objcopy"
READELF = CROSS + "readelf"

# SC9830: DRAM at 0x80000000 and XNU virtual base is also 0x80000000.
PHYS = 0x80000000
VIRT = 0x80000000
# J3_MEM=big: up to just below the framebuffer's 1 MiB section (0x9eb00000).  exy_page_skip keeps
# iOS out of the modem's areas on the way.  Default: 120 MiB, up to the first of them.
MEMSIZE = 0x1eb00000 if os.environ.get("J3_MEM") == "big" else 0x07800000
PRAM_PA = 0x94000000        # persistent RAM (unused by XNU MEMSIZE)
FB_PA = 0x9eb74000
FB_W, FB_H, FB_BPP = 720, 1280, 32
PAGE = 0x1000

# Internal eMMC md0/md1 layout (docs/ROOTFS-LAYOUT.md, tools/j3ptable.py).
EMMC_SYSTEM_LBA = 671744        # GPT SYSTEM, 2 GiB partition
EMMC_USERDATA_LBA = 4947968     # GPT userdata
EMMC_ROOT_SIZE = 0x7ffff000     # md0 size announced via RAMDisk (<= SYSTEM)
# md1: first 1 GiB of userdata, or with J3_VAR=big all of its 10297344 sectors but the last 16 MiB, which
# hold the crash log (1 MiB after md1's end).  The HFS+ volume must have the same size (tools/hfs_grow.py):
# a 1 GiB kernel would write its crash log into a big volume.
EMMC_VAR_SECTORS = 10297344 - 32768 if os.environ.get("J3_VAR") == "big" else 1 << 21

MDEV_COUNT_SITE = 0x800d47e0
MDEV_COUNT_ORIG = bytes.fromhex("c4f804b001eb02300138bef201fc2060")
MDEV_COUNT_NEW = bytes.fromhex("c4f804b04ff48050b0fbf1f050432060")

# Zero areas in the exact n94 kernelcache (same as m0xnu)
STUB_AREA = (0x800c5110, 0x800c6000)  # core shim .text must fit here
HDR_AREA = (0x80001a20, 0x80002000)   # unused for now (no stub/traces/vectors)
DRV_AREA = (0x81100a48, 0x81124ef8)   # .drv code/data region (VXE __text)
DRV_KEXT_MATCH = (b"vxe,s5l8940x", b"vxe,s5l8945x")
PRELINK_INFO_VA, PRELINK_INFO_SIZE = 0x811ac000, 0xac000

TIMER_INIT_SITE = 0x80388958
TIMER_INIT_ORIG = bytes.fromhex("42f214016ff00042425042f210010122425042f21801002c4250")
AMFI_BOOTARG_GATE = 0x80764fec
AMFI_BOOTARG_ORIG = bytes.fromhex("71d0")
AMFI_TC_INIT_SITE = 0x807650da
AMFI_TC_INIT_ORIG = bytes.fromhex("c0f80080")
TBD_OPS = 0x803f5790
TBD_OPS_ORIG = struct.pack("<4I", 0x800c8bcc, 0x800c8be0, 0x800c8c0c, 0x800c8c20)

# Kernel fixes for SC9830 (phys == virt like A5: do NOT apply m0xnu's first
# vector-page patch; the original n94 code is correct for identity mapping).
KPATCH = {
    # bsd_init (IOKitInitializeTime): wait for IORTC 1 ms instead of 30 s
    0x8027bb8a: (bytes.fromhex("4af600410546cff623410622"),
                 bytes.fromhex("44f240210546c0f20f010022")),
    # AppleARMCPU::start: pmgr is disabled so function-enable_core is NULL
    0x8054c5c2: (bytes.fromhex("59d0"), bytes.fromhex("00bf")),
    # hfs_mountfs: force skip IOBSDIsMediaEjectable block (non-root var mount).
    # Internal eMMC is never ejectable; avoids IOService waitForMatchingService.
    0x80256378: (bytes.fromhex("1798"), bytes.fromhex("0020")),
    # AppleKeyStore userspace bypasses (ported from m0xnu):
    # no software effaceable/AES accelerator wait, bypass systembag wait and
    # lock-state queries so keybagd/securityd/container manager don't deadlock.
    0x80fa0986: (bytes.fromhex("00f0f9fc"), bytes.fromhex("002000bf")),
    0x80fa125c: (bytes.fromhex("15f002fc"), bytes.fromhex("002000bf")),
    0x80fa1b10: (bytes.fromhex("90b5"), bytes.fromhex("7047")),
    0x80fa24b4: (bytes.fromhex("0020"), bytes.fromhex("0420")),
    0x80fa2504: (bytes.fromhex("fdf7a0ff"), bytes.fromhex("002000bf")),
    0x80fa36be: (bytes.fromhex("58b9"), bytes.fromhex("0be0")),
    0x80fa36d4: (bytes.fromhex("f4d0"), bytes.fromhex("00bf")),
    0x80fa374c: (bytes.fromhex("f4d0"), bytes.fromhex("00bf")),
    0x80fa37d2: (bytes.fromhex("f4d0"), bytes.fromhex("00bf")),
    0x80fa38b0: (bytes.fromhex("f4d0"), bytes.fromhex("00bf")),
    0x80fa3ecc: (bytes.fromhex("72d0"), bytes.fromhex("00bf")),
    0x80fa3fca: (bytes.fromhex("f4d0"), bytes.fromhex("00bf")),
    # Non-CPROTECT HFS+ /private/var: return 0 instead of ENOTSUP(45) on
    # cprotect class/protection queries used by containermanagerd/SpringBoard.
    0x8026bfa6: (bytes.fromhex("2d26"), bytes.fromhex("0026")),
    0x8026c0d4: (bytes.fromhex("2d25"), bytes.fromhex("0025")),
    0x8028d554: (bytes.fromhex("2d20"), bytes.fromhex("0020")),
    0x8028d616: (bytes.fromhex("2d20"), bytes.fromhex("0020")),
    # IOSurfaceRoot::start: skip nonexistent Apple /vram & /arm-io/edram
    # regions so IOSurfaceCreate falls back to system RAM.
    0x80616806: (bytes.fromhex("d0b1"), bytes.fromhex("1ae0")),
    0x80616850: (bytes.fromhex("e0b1"), bytes.fromhex("1ce0")),
}

HOOKS = {
    0x803891bc: (bytes.fromhex("b0b502af04464df2"), "exy_putc"),
    0x80366e40: (bytes.fromhex("b0b502af05460c46"), "exy_cpu_signal"),
    0x800287bc: (bytes.fromhex("b0b502af4df69e65"), "exy_tap_conslog"),
    0x80364c94: (bytes.fromhex("80b56f4682b043f6"), "exy_gmt_time"),
    0x80364cc4: (bytes.fromhex("014643f61e30c0f2"), "exy_set_gmt_time"),
    0x80363c08: (bytes.fromhex("b0b502af0d460168"), "exy_get_utc_time"),
    0x80363c20: (bytes.fromhex("0268d2f888231047"), "exy_set_utc_time"),
    0x8055189c: (bytes.fromhex("f0b503af4df8048d"), "exy_get_utc_time"),
    0x80551938: (bytes.fromhex("b0b502af87b01748"), "exy_set_utc_time"),
    0x800ce390: (bytes.fromhex("b0b502af48f24e10"), "exy_cons_putc"),
    0x80364390: (bytes.fromhex("f0b503af2de9000d"), "exy_halt_restart"),
    0x80f9fef0: (bytes.fromhex("b0b502af83b0bd68"), "exy_aks_get_device_state"),
    0x80faf5a4: (bytes.fromhex("f0b503af82b01546"), "exy_aks_get_config"),
    0x80fa1234: (bytes.fromhex("f0b503af05462c46"), "exy_aks_find_aes"),
    0x80f9f35c: (bytes.fromhex("f0b503af2de9000d"), "exy_aks_hw_aes"),
    0x80fa0dec: (bytes.fromhex("f0b503af2de90005"), "exy_aks_wrap_key"),
    0x80fa0ffc: (bytes.fromhex("f0b503af2de90005"), "exy_aks_unwrap_key"),
    0x80fa1d90: (bytes.fromhex("f0b503af2de9000d"), "exy_aks_device_lock"),
    # Run 123: trap sleep/debugger terminals to see if they are the freeze.
    0x800be0ec: (bytes.fromhex("f0b503af2de90005"), "exy_ml_arm_sleep_hook"),
    0x800c9d44: (bytes.fromhex("0146002000f000b8"), "exy_debugger_hook"),
}

# Run 113: panic entry hooks.  The old Run 66 call-site hook only caught
# one unaligned-kernel-data-access panic.  Hook both panic entry points so
# every panic path takes a raw-eMMC diagnostic snapshot before printing.
CALL_HOOKS = {}
ENTRY_HOOKS = {
    0x80020ec0: (bytes.fromhex("83b0f0b5"), "exy_panic_entry_a", 0x80020ec4),
    0x80020f6c: (bytes.fromhex("81b0f0b5"), "exy_panic_entry_b", 0x80020f70),
}

VTABLE_HOOKS = {
    0x80f0c420: (0x80f0b5a9, "exy_aic_read"),
    0x80404908: (0x800d4461, "exy_md_strategy"),  # memdev mdevbdevsw.d_strategy
    0x80f0c424: (0x80f0b5c1, "exy_aic_write"),
    0x80579038: (0x8054cb9d, "exy_cpu_quiesce"),
    0x8057903c: (0x8054cbcd, "exy_cpu_start"),
}

DT_SET = {
    ("cpu0", "timebase-frequency"): 32768,
    ("cpu0", "fixed-frequency"): 32768,
    ("cpu0", "clock-frequency"): 1500000000,
    ("cpu0", "bus-frequency"): 200000000,
    ("cpu0", "memory-frequency"): 400000000,
    ("cpu0", "peripheral-frequency"): 100000000,
    # arm-io child offsets are relative to this window:
    ("arm-io", "ranges"): (0, 0x70000000, 0x10000000),
    ("uart0", "reg"): (0x00100000, 0x1000),     # physical 0x70100000 (UART1)
    ("aic", "reg"): (0x00200000, 0x10000),       # physical 0x70200000 (unused: hooked)
    ("pram", "reg"): (PRAM_PA, 0x10000),
    # deterministic non-zero seed (reproducible builds; all-zero panics XNU)
    ("chosen", "random-seed"): lambda n: bytes((0x41 + (i * 17)) & 0xff for i in range(n)),
    ("chosen", "nvram-proxy-data"): lambda n: nvram_image(n),
    ("chosen", "display-scale"): 2,
    ("chosen", "board-id"): 8,
    ("chosen", "chip-id"): 0x8940,
    ("chosen", "unique-chip-id"): (0x4558594E, 0x34343132),
    # Run 240: iOS (MGGetProductType) looks this up in a table to know which product it runs on.  Apple's file has the bytes of each word the
    # other way round, and iBoot, which we do not have, must turn them; until Run 239 every program was told "unknown product".
    ("product", "product-id"): bytes.fromhex("c079cf0f893fe51f5fe7e19ce5a24f81cd854aeb"),
}

DT_RENAME = {
    ("device-tree", "secure-root-prefix"): "x-secure-root-prefix",
    ("arm-io", "bus-timeout"): "x-bus-timeout",
}
for _c in range(4):
    for _p in ("function-cpu_idle", "function-platform_cache",
               "function-enable_core"):
        DT_RENAME[(f"cpu{_c}", _p)] = "x-" + _p

# J3_GL=1: offer the graphics chip to programs through Apple's SGXDriver543 (tools/xnushim_j3/mali.c).
# J3_GL=2: iOS itself (backboardd) draws with it.
J3_GL = os.environ.get("J3_GL") in ("1", "2")
ARM_IO_KEEP = {"aic", "uart0", "clcd"} | ({"sgx"} if J3_GL else set())
TOP_OFF = {"buttons", "dock", "charger", "baseband", "backlight", "sacm"}


def align(x, a):
    return (x + a - 1) & ~(a - 1)


def nvram_image(n):
    def part(sig, size, name, body=b""):
        h = bytearray(struct.pack("<BBH12s", sig, 0, size // 16, name))
        c = h[0]
        for b in h[2:]:
            c += b
            c = (c & 0xFF) + (c >> 8)
        h[1] = c
        return bytes(h) + body + bytes(size - 16 - len(body))
    half = n // 2 & ~15
    common_vars = b"platform-uuid=S3IOS935EXY4412!\x00"
    img = part(0x70, half, b"common", common_vars) + part(0x7F, n - half, b"wwwwwwwwwwww")
    assert len(img) == n and n % 16 == 0
    return img


def macho_segments(m):
    assert struct.unpack_from("<II", m) == (0xFEEDFACE, 12), "need 32-bit ARM Mach-O"
    segs, entry, off = [], None, 28
    for _ in range(struct.unpack_from("<I", m, 16)[0]):
        cmd, size = struct.unpack_from("<II", m, off)
        if cmd == 1:  # LC_SEGMENT
            va, vs, fo, fs = struct.unpack_from("<IIII", m, off + 24)
            if vs:
                segs.append((va, vs, fo, fs))
        elif cmd == 5:  # LC_UNIXTHREAD r15
            entry = struct.unpack_from("<I", m, off + 16 + 15 * 4)[0]
        off += size
    return sorted(segs, key=lambda s: s[0]), entry


def arm_bl(site, target):
    off = target - (site + 8)
    assert off % 4 == 0 and -(1 << 25) <= off < (1 << 25)
    return 0xEB000000 | ((off >> 2) & 0xFFFFFF)


def arm_b(site, target):
    off = target - (site + 8)
    assert off % 4 == 0 and -(1 << 25) <= off < (1 << 25)
    return 0xEA000000 | ((off >> 2) & 0xFFFFFF)


def thumb_bl(site, target):
    assert target & 1
    off = (target & ~1) - (site + 4)
    assert -(1 << 24) <= off < (1 << 24), f"thumb_bl out of range: {site:#x}->{target:#x} ({off:#x})"
    s = (off >> 24) & 1
    i1, i2 = (off >> 23) & 1, (off >> 22) & 1
    j1, j2 = (~i1 ^ s) & 1, (~i2 ^ s) & 1
    return 0xF000 | (s << 10) | ((off >> 12) & 0x3FF), 0xD000 | (j1 << 13) | (j2 << 11) | ((off >> 1) & 0x7FF)


def thumb_b_w(site, target):
    """Encode Thumb-2 unconditional B.W (T4, no link, preserves LR)."""
    off = (target & ~1) - (site + 4)
    assert off % 2 == 0 and -(1 << 24) <= off < (1 << 24), \
        f"thumb_b_w out of range: {site:#x}->{target:#x} ({off:#x})"
    s = (off >> 24) & 1
    i1, i2 = (off >> 23) & 1, (off >> 22) & 1
    j1, j2 = (~i1 ^ s) & 1, (~i2 ^ s) & 1
    return (0xF000 | (s << 10) | ((off >> 12) & 0x3FF),
            0x9000 | (j1 << 13) | (j2 << 11) | ((off >> 1) & 0x7FF))


def thumb_bl_target(site, h1, h2):
    """Decode a Thumb BL immediate (returns target|1)."""
    if (h1 & 0xF800) != 0xF000 or (h2 & 0xD000) != 0xD000 or not (h2 & 0x1000):
        return None
    s = (h1 >> 10) & 1
    hi = h1 & 0x3FF
    j1 = (h2 >> 13) & 1
    j2 = (h2 >> 11) & 1
    lo = h2 & 0x7FF
    i1 = (~(j1 ^ s)) & 1
    i2 = (~(j2 ^ s)) & 1
    off = (s << 24) | (i1 << 23) | (i2 << 22) | (hi << 12) | (lo << 1)
    off -= (s << 25)
    return (site + 4 + off) | 1


def macho_cdhash(data):
    """Extract the 20-byte SHA-1 CDHash from a 32-bit signed Mach-O's LC_CODE_SIGNATURE."""
    magic, _, _, _, ncmds, _, _ = struct.unpack_from("<7I", data, 0)
    assert magic == 0xFEEDFACE, "not a 32-bit Mach-O"
    off = 28
    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == 0x1D:  # LC_CODE_SIGNATURE
            doff, dsize = struct.unpack_from("<II", data, off + 8)
            smagic, _, count = struct.unpack_from(">III", data, doff)
            assert smagic == 0xFADE0CC0, "bad SuperBlob magic"
            for i in range(count):
                slot, boff = struct.unpack_from(">II", data, doff + 12 + i * 8)
                bmagic, blen = struct.unpack_from(">II", data, doff + boff)
                if slot == 0 and bmagic == 0xFADE0C02:
                    return hashlib.sha1(data[doff + boff:doff + boff + blen]).digest()
            raise ValueError("no CodeDirectory in LC_CODE_SIGNATURE")
        off += cmdsize
    raise ValueError("no LC_CODE_SIGNATURE in Mach-O")


def load_trust_cache_hashes(paths):
    """Read 20-byte SHA-1 CDHashes from signed Mach-Os or hex-line text files."""
    hashes = []
    for p in paths:
        data = open(p, "rb").read()
        if data[:4] == b"\xce\xfa\xed\xfe":
            hashes.append(macho_cdhash(data))
        else:
            for line in data.decode().splitlines():
                h = line.split("#", 1)[0].strip()
                if h:
                    b = bytes.fromhex(h)
                    assert len(b) == 20, f"{p}: CDHash must be 20 bytes"
                    hashes.append(b)
    return hashes


def pack_trust_cache(hashes):
    """Pack AMFI loaded_trust_caches node: next(0), uuid(16), count(4), hashes."""
    uniq = sorted(set(hashes))
    uuid = hashlib.sha1(b"".join(uniq)).digest()[:16]
    return struct.pack("<I16sI", 0, uuid, len(uniq)) + b"".join(uniq)


def dt_fixup(dt, ramdisk=None):
    dt = bytearray(dt)

    def walk(off, parent=None):
        nprops, nchildren = struct.unpack_from("<II", dt, off)
        off += 8
        name, props = None, {}
        for _ in range(nprops):
            ln = struct.unpack_from("<I", dt, off + 32)[0]
            struct.pack_into("<I", dt, off + 32, ln & 0x7FFFFFFF)
            pname = dt[off:off + 32].split(b"\0")[0].decode()
            props[pname] = (off + 36, ln & 0x7FFFFFFF)
            if pname == "name":
                name = dt[off + 36:off + 36 + (ln & 0x7FFFFFFF)].split(b"\0")[0].decode()
            off += 36 + align(ln & 0x7FFFFFFF, 4)
        for (node, pname), val in DT_SET.items():
            if node == name and pname in props:
                if callable(val):
                    val = val(props[pname][1])
                if not isinstance(val, bytes):
                    val = (struct.pack(f"<{len(val)}I", *val)
                           if isinstance(val, tuple) else struct.pack("<I", val))
                assert props[pname][1] == len(val), (node, pname, props[pname][1], len(val))
                dt[props[pname][0]:props[pname][0] + len(val)] = val
        for (node, pname), new in DT_RENAME.items():
            if node == name and pname in props:
                o = props[pname][0] - 36
                dt[o:o + 32] = new.encode().ljust(32, b"\0")
        if ramdisk and name == "memory-map":
            o, ln = props["MemoryMapReserved-0"]
            assert ln == 8
            dt[o - 36:o - 4] = b"RAMDisk".ljust(32, b"\0")
            dt[o:o + 8] = struct.pack("<II", *ramdisk)
        if (parent == "arm-io" and name not in ARM_IO_KEEP) or \
           (parent == "device-tree" and name in TOP_OFF):
            for k in (["compatible"] if "compatible" in props else ["device_type", "name"]):
                if k in props:
                    o, ln = props[k]
                    dt[o:o + ln] = b"disabled".ljust(ln, b"\0")[:ln - 1].ljust(ln, b"\0")
        for _ in range(nchildren):
            off = walk(off, name)
        return off

    assert walk(0) <= len(dt)
    return bytes(dt)


def boot_args(top, dt_phys, dt_len, cmdline):
    cmd_b = cmdline.encode()
    assert len(cmd_b) < 256
    # The shim owns the framebuffer console directly; leaving Boot_Video
    # zeroed prevents XNU's native vc console from drawing over it.
    video = (0, 0, 0, 0, 0, 0)
    # struct boot_args, pexpert/pexpert/arm/boot.h (32-bit)
    ba = struct.pack("<HHIIII6IIII256sII", 1, 2, VIRT, PHYS, MEMSIZE, top,
                     *video, 0, dt_phys, dt_len, cmd_b, 0, MEMSIZE)
    assert len(ba) == 0x140, len(ba)
    return ba


# Bring-up checkpoints (painted as bars on the panel at row y, 8 px high).
# Each site is an existing Thumb BL; it is redirected to a stub that paints
# the bar, then calls the original target and returns with its result.
# (label, site, color, row, post_return_color_or_None, post_row)
CHECKPOINTS = []

# ARM _start checkpoints: (label, site, original_instruction_word, next, color, row)
ENTRY_CHECKPOINTS = []


def build_stubs(resolved):
    """Assemble entry/MMU/checkpoint stubs into HDR_AREA.

    resolved: list of (label, site, original_target_thumb, color, row,
    post_color, post_row).  Returns (code, {label: address}).
    """
    def bar_arm(row, color, lbl):
        addr = FB_PA + row * FB_W * 4
        return (f"        ldr     r2, ={addr:#x}\n"
                f"        ldr     r3, ={color:#x}\n"
                f"        ldr     r4, ={FB_W * 8}\n"
                f"{lbl}:      str     r3, [r2], #4\n"
                f"        subs    r4, r4, #1\n"
                f"        bne     {lbl}\n")

    L = [
        ".syntax unified",
        ".arch armv7-a",
        ".arm",
        ".global entry_mark",
        "entry_mark:",
        "        push    {r0-r4, lr}",
        "        mov     r1, #0",
        bar_arm(1000, 0xffffff00, "Lem"),
        "        pop     {r0-r4, lr}",
        "        mov     r1, #0                 @ preserve original entry semantics",
        "        ldr     pc, =0x800c70cc",
        "        .ltorg",
        "",
        ".global fb_map",
        "fb_map:",
        "        orr     r7, r6, #0x0c         @ index 3: PRRR[3]=Strongly-ordered",
        "        movw    r2, #0",
        "        movt    r2, #0x9eb0           @ framebuffer 0x9eb..0x9ee (4 MiB)",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x27ac",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x9ec0",
        "        orr     r2, r2, r7",
        "        add     r5, r5, #4",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x9ed0",
        "        orr     r2, r2, r7",
        "        add     r5, r5, #4",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x9ee0",
        "        orr     r2, r2, r7",
        "        add     r5, r5, #4",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x9ff0           @ persistent RAM log 0x9ff00000",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x27fc",
        "        add     r4, r4, r5",
        "        str     r2, [r4]",
        "        sub     r4, r4, r5",
        "        @ identity-map peripheral 1 MiB sections (uncached, XN=0)",
        "        movw    r2, #0",
        "        movt    r2, #0x1200           @ GICD/GICC 0x12001000/0x12002000",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x480",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x4000           @ GPTIMER0/ADI 0x4005xxxx/0x4003xxxx",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x1000",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x4020           @ AP watchdog 0x40290000",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x1008",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x4030           @ CA7 watchdog 0x40310000",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x100c",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        @ eMMC sdhost 0x20600000, AHB 0x20e00000, APBCKG 0x21500000,",
        "        @ and uncached SDMA scratch window 0x9fe00000.",
        "        movw    r2, #0",
        "        movt    r2, #0x2060",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x818",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x20e0",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x838",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x2150",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x854",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        movw    r2, #0",
        "        movt    r2, #0x9fe0",
        "        orr     r2, r2, r7",
        "        movw    r5, #0x27f8",
        "        add     r5, r4, r5",
        "        str     r2, [r5]",
        "        b       0x800c72b8",
        "",
        ".global entry_done",
        "entry_done:",
        "        push    {r0-r4, lr}",
        bar_arm(1022, 0xff00ff00, "Led"),
        "        pop     {r0-r4, lr}",
        "        bx      lr",
        "        .ltorg",
        "",
    ]
    for name, site, word, nxt, color, row in ENTRY_CHECKPOINTS:
        addr = FB_PA + row * FB_W * 4
        lbl = "L" + name
        L += [
            ".arm",
            ".balign 4",
            f".global {name}",
            f"{name}:",
            "        push    {r0, r1, r3, lr}",
            f"        .inst   0x{word:08x}",
            f"        ldr     r0, ={addr:#x}",
            f"        ldr     r1, ={color:#x}",
            f"        ldr     r3, ={FB_W * 8}",
            f"{lbl}:      str     r1, [r0], #4",
            "        subs    r3, r3, #1",
            f"        bne     {lbl}",
            "        pop     {r0, r1, r3, lr}",
            f"        b       {nxt:#x}",
            "        .ltorg",
            "",
        ]
    L += [
        ".thumb",
        ".balign 2",
    ]
    for name, site, orig, color, row, pcolor, prow in resolved:
        lbl = "L" + name
        addr = FB_PA + row * FB_W * 4
        L += [
            ".thumb_func",
            f".global {name}",
            f"{name}:",
            "        push    {r4, lr}",
            "        push    {r0-r3}",
            f"        ldr     r0, ={addr:#x}",
            f"        ldr     r1, ={color:#x}",
            f"        ldr     r2, ={FB_W * 8}",
            f"{lbl}:      str     r1, [r0]",
            "        adds    r0, r0, #4",
            "        subs    r2, r2, #1",
            f"        bne     {lbl}",
            "        pop     {r0-r3}",
            f"        ldr     r4, ={orig:#x}",
            "        blx     r4",
        ]
        if pcolor is not None:
            paddr = FB_PA + prow * FB_W * 4
            plbl = lbl + "p"
            L += [
                "        push    {r0-r3}",
                f"        ldr     r0, ={paddr:#x}",
                f"        ldr     r1, ={pcolor:#x}",
                f"        ldr     r2, ={FB_W * 8}",
                f"{plbl}:      str     r1, [r0]",
                "        adds    r0, r0, #4",
                "        subs    r2, r2, #1",
                f"        bne     {plbl}",
                "        pop     {r0-r3}",
            ]
        L += [
            "        ldr.w   r12, [sp, #4]",
            "        ldr     r4, [sp, #0]",
            "        add     sp, sp, #8",
            "        bx      r12",
            "        .ltorg",
            "",
        ]
    src = "\n".join(L) + "\n"
    with tempfile.TemporaryDirectory() as d:
        s = os.path.join(d, "stubs.S")
        o = os.path.join(d, "stubs.o")
        e = os.path.join(d, "stubs.elf")
        b = os.path.join(d, "stubs.bin")
        open(s, "w").write(src)
        subprocess.run([CC, "-mcpu=cortex-a7", "-marm", "-ffreestanding",
                        "-nostdlib", "-c", s, "-o", o], check=True)
        subprocess.run([CC, "-mcpu=cortex-a7", "-marm", "-nostdlib",
                        f"-Wl,-Ttext=0x{HDR_AREA[0]:x}", "-Wl,--build-id=none",
                        "-o", e, o], check=True)
        subprocess.run([OBJCOPY, "-O", "binary", e, b], check=True)
        code = open(b, "rb").read()
        st = subprocess.run([READELF, "-sW", e], capture_output=True, text=True, check=True).stdout
        syms = {}
        for line in st.splitlines():
            f = line.split()
            if len(f) == 8 and f[0].endswith(":") and f[0][:-1].isdigit() and f[6] != "UND":
                syms[f[7]] = int(f[1], 16)
    assert len(code) <= HDR_AREA[1] - HDR_AREA[0], \
        f"checkpoint stubs overflow HDR_AREA: {len(code)} > {HDR_AREA[1]-HDR_AREA[0]}"
    return code, syms


EXC_PAGE_PA = 0x81273000  # free page between shim_data end and top


def wifi_file():
    """out/j3wifi.bin for SYSTEM (/usr/share/j3wifi.bin): main firmware, filled up to 0xc0000, and this phone's radio
    settings (tools/wifi/rfpack.py), then Wi-Fi address and serial number (a 4 KiB piece each).  Returns the sum that wifi.c compares.  Never in this repository."""
    p = os.path.join(os.path.dirname(SHIM_DIR), "..", "fw", "wifi")
    fw = open(os.path.join(p, "sc2331_fw.bin"), "rb").read()
    rf = open(os.path.join(p, "rfpara.bin"), "rb").read()
    assert len(fw) == 661552 and hashlib.sha256(fw).hexdigest().startswith("659b0fd5"), "not the known sc2331_fw.bin"
    assert len(rf) == 4096
    mac = bytes.fromhex(open(os.path.join(p, "mac.txt")).read().strip().replace(":", ""))  # this phone's Wi-Fi address
    assert len(mac) == 6 and not mac[0] & 1 and any(mac)
    sn = os.path.join(p, "serial.txt")  # optional: this phone's serial number
    sn = open(sn).read().strip().encode("ascii") if os.path.exists(sn) else b""
    assert len(sn) < 24 and (not sn or sn.isalnum())
    data = fw.ljust(0xc0000, b"\0") + rf + (mac.ljust(8, b"\0") + sn).ljust(4096, b"\0")
    with open(os.path.join(p, "..", "..", "out", "j3wifi.bin"), "wb") as f:
        f.write(data)
    s = 0
    for (v,) in struct.iter_unpack("<I", data):
        s = ((s << 1 | s >> 31) + v) & 0xffffffff
    return s


def build_exc_page():
    """Assemble the early high-vector diagnostic page (4 KiB max)."""
    srcp = os.path.join(SHIM_DIR, "exc_handler.S")
    with tempfile.TemporaryDirectory() as d:
        o = os.path.join(d, "exc.o")
        e = os.path.join(d, "exc.elf")
        b = os.path.join(d, "exc.bin")
        subprocess.run([CC, "-mcpu=cortex-a7", "-marm", "-ffreestanding",
                        "-nostdlib", "-c", srcp, "-o", o], check=True)
        subprocess.run([CC, "-mcpu=cortex-a7", "-marm", "-nostdlib",
                        f"-Wl,-Ttext=0x{EXC_PAGE_PA:x}", "-Wl,--build-id=none",
                        "-o", e, o], check=True)
        subprocess.run([OBJCOPY, "-O", "binary", e, b], check=True)
        code = open(b, "rb").read()
    assert len(code) <= PAGE, f"exc page overflow: {len(code)}"
    return code


def build_shim(text_va, data_va):
    cflags = ["-mthumb", "-march=armv7-a", "-mfloat-abi=soft", "-fcall-used-r9",
              "-Os", "-ffreestanding", "-fno-builtin", "-nostdlib",
              "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
              "-Wall", "-Werror", f"-I{SHIM_DIR}"]
    if os.environ.get("J3_GPU_TEST") in ("1", "2", "3"):
        cflags.append("-DJ3_GPU_TEST=" + os.environ["J3_GPU_TEST"])
    if os.environ.get("J3_BATTERY") == "1":
        cflags.append("-DJ3_BATTERY")
    if J3_GL:
        assert os.environ.get("J3_GPU_TEST") in ("1", "2", "3"), "J3_GL needs J3_GPU_TEST: it powers the chip"
        cflags.append("-DJ3_GL=" + os.environ["J3_GL"])
    with tempfile.TemporaryDirectory() as d:
        if os.environ.get("J3_WIFI") == "1":    # Samsung's file, never in this repository
            fdl = open(os.path.join(os.path.dirname(SHIM_DIR), "..", "fw", "wifi", "sc2331_fdl.bin"), "rb").read()
            assert len(fdl) == 7288 and hashlib.sha256(fdl).hexdigest().startswith("065474b8"), "not the known sc2331_fdl.bin"
            with open(os.path.join(d, "wcn_fdl.h"), "w") as h:
                h.write("static const uint8_t wcn_fdl[0x2000] = {%s};\n" % ",".join(map(str, fdl)))
                h.write("#define WCN_FILE_SUM %#xu\n" % wifi_file())
            cflags += ["-DJ3_WIFI", f"-I{d}"]
        elf = os.path.join(d, "shim.elf")
        objs = []
        for src in ("shim.c", "fb.c", "font8x8.c", "shim_hw.c", "emmc.c", "aks.c", "disp.c", "touch.c", "buttons.c", "battery.c", "motor.c", "sound.c", "gpu.c", "mali.c", "rtc.c", "smp.c", "diag.c", "wifi.c"):
            obj = os.path.join(d, src[:-2] + ".o")
            subprocess.run([CC, *cflags, "-c", "-o", obj, f"{SHIM_DIR}/{src}"], check=True)
            if src in ("emmc.c", "aks.c", "disp.c", "touch.c", "buttons.c", "battery.c", "motor.c", "sound.c", "gpu.c", "mali.c", "rtc.c", "smp.c", "diag.c", "wifi.c"):
                subprocess.run([CROSS + "objcopy", "--prefix-alloc-sections=.drv", obj], check=True)
            objs.append(obj)
        # Everything executable must live in the kernel __TEXT padding:
        # XNU's early pmap marks __PRELINK_TEXT (the old .drv region) non-
        # executable by the time PE_init_platform calls exy_timer_init.
        subprocess.run([CC, *cflags,
                        f"-Wl,--defsym=TEXT_BASE={text_va:#x}",
                        f"-Wl,--defsym=DATA_BASE={data_va:#x}",
                        f"-Wl,--defsym=DRV_BASE={DRV_AREA[0]:#x}",
                        f"-Wl,-T,{SHIM_DIR}/shim.ld", "-Wl,-e,0", "-o", elf,
                        f"{SHIM_DIR}/fiq.S", f"{SHIM_DIR}/taps.S",
                        *objs, "-lgcc"], check=True)
        st = subprocess.run([READELF, "-sW", elf], capture_output=True, text=True, check=True).stdout
        syms = {}
        for line in st.splitlines():
            f = line.split()
            if len(f) == 8 and f[0].endswith(":") and f[0][:-1].isdigit() and f[6] != "UND":
                syms[f[7]] = int(f[1], 16)
        out = []
        for sec in (".text", ".data", ".drv"):
            b = os.path.join(d, sec[1:] + ".bin")
            subprocess.run([OBJCOPY, "-O", "binary", "-j", sec, elf, b], check=True)
            out.append(open(b, "rb").read())
        return out[0], out[1], out[2], syms


def build(cmdline, emmc_root=False, emmc_var=False, trust_cache=()):
    m = open(KERNEL, "rb").read()
    dt_raw = open(DTREE, "rb").read()
    segs, entry = macho_segments(m)
    start = segs[0][0] & ~0  # identity PHYS==VIRT
    assert start == 0x80001000, hex(start)
    kend = max(va + vs for va, vs, _, _ in segs)

    dt_phys = align(kend, PAGE)
    ba_phys = align(dt_phys + len(dt_raw), PAGE)
    data_phys = ba_phys + PAGE
    data_va = data_phys  # identity

    shim, shim_data, drv, syms = build_shim(STUB_AREA[0], data_va)
    assert STUB_AREA[0] + len(shim) <= STUB_AREA[1], \
        f"core shim overflow: {len(shim)} > {STUB_AREA[1]-STUB_AREA[0]}"
    assert DRV_AREA[0] + len(drv) <= DRV_AREA[1], \
        f"drv shim overflow: {DRV_AREA[0]+len(drv):#x} > {DRV_AREA[1]:#x}"
    tc = pack_trust_cache(load_trust_cache_hashes(trust_cache)) if trust_cache else b""
    tc_phys = align(data_phys + len(shim_data), PAGE)
    rd_phys = align(tc_phys + len(tc), PAGE)
    dt = dt_fixup(dt_raw, (rd_phys, EMMC_ROOT_SIZE) if emmc_root else None)
    end_data = rd_phys if emmc_root else tc_phys + len(tc)
    top = align(end_data, 0x4000)
    assert top <= 0x84000000, hex(top)

    img = bytearray(top - start)

    def put(va, data):
        o = va - start
        assert 0 <= o and o + len(data) <= len(img), f"put {va:#x}+{len(data):#x} out of image"
        img[o:o + len(data)] = data

    for va, vs, fo, fs in segs:
        put(va, m[fo:fo + min(fs, vs)])
    for va, (old, new) in KPATCH.items():
        o = va - start
        assert img[o:o + len(old)] == old, f"KPATCH {va:#x} mismatch"
        img[o:o + len(new)] = new
    put(STUB_AREA[0], shim)
    put(data_phys, shim_data)
    if tc:
        put(tc_phys, tc)
        put(syms["exy_tc_head"], struct.pack("<I", tc_phys))
    put(DRV_AREA[0], drv)
    # The idle helper's WFI (a nop since Run 125): b exy_idle_wait, ARM to ARM (taps.S)
    site, d = 0x800c838c, syms["exy_idle_wait"] - (0x800c838c + 8)
    assert img[site - start:site - start + 4] == bytes.fromhex("03f020e3") and not d & 3 and abs(d) < 1 << 25, "idle WFI moved"
    put(site, struct.pack("<I", 0xea000000 | (d >> 2 & 0xffffff)))
    # pmap_startup: cmp r9, r3; beq 0x800330f2 -> bl exy_page_skip (Thumb to Thumb)
    site, old = 0x80033086, bytes.fromhex("994533d0")
    assert img[site - start:site - start + 4] == old, "pmap_startup loop moved"
    d = (syms["exy_page_skip"] & ~1) - (site + 4)
    assert 0 <= d < 1 << 22
    put(site, struct.pack("<2H", 0xf000 | (d >> 12), 0xf800 | ((d >> 1) & 0x7ff)))
    ncpus = next((int(t[5:]) for t in cmdline.split() if t.startswith("cpus=")), 1)
    assert ncpus in (1, 2), "only cores 0 and 1 have a timer"
    put(syms["exy_ncpus"], struct.pack("<I", ncpus))
    if ncpus > 1:
        # cpu_idle takes the core out of cache coherency (bic r5, r5, #0x40: ACTLR.SMP) on each idle
        # pass.  That is Cortex-A9 code; a Cortex-A7 must keep the bit set while its caches are on.
        site, old = 0x800bd404, bytes.fromhex("25f04005")
        assert img[site - start:site - start + 4] == old, "cpu_idle moved"
        put(site, bytes.fromhex("25f00005"))
    # Cache flushes of 512 KiB (c_bulksize_op) and more empty the first-level cache only and leave the second level to
    # Apple's own controller.  The Cortex-A7's second level is built in: old lines stayed there and were written over
    # new pictures later (black dashes in the app switcher).  No limit: always line by line, which reaches both levels.
    # mov.w r1,#-1 (was ldr.w r1,[lr,#0x18]); str.w r1,[lr,#0x2c] stays; str.w r1,[lr,#0x28] (was r0)
    site, old = 0x800bde1a, bytes.fromhex("def81810cef82c10cef82800")
    assert img[site - start:site - start + 12] == old, "cache size setup moved"
    put(site, bytes.fromhex("4ff0ff31cef82c10cef82810"))
    # Microseconds (exy_div0_usec in taps.S): the exit of __udivsi3 for a division by 0; mov.w r0,#0; bx lr
    site, old = 0x803931e8, bytes.fromhex("4ff000007047")
    assert img[site - start:site - start + 6] == old, "divide routine moved"
    put(site, struct.pack("<HH", *thumb_b_w(site, syms["exy_div0_usec"])))
    # commpage_set_timestamp: programs work out the time themselves with a factor that cannot be more than 1 microsecond
    # per tick.  Leave their copy empty, so that gettimeofday asks the kernel.  bne.w -> b.w to the function's end
    site, old = 0x800cdaaa, bytes.fromhex("40f08380")
    assert img[site - start:site - start + 4] == old, "commpage_set_timestamp moved"
    put(site, struct.pack("<HH", *thumb_b_w(site, 0x800cdbb4)))
    put(syms["exy_smp_boot_info"] + 12, struct.pack("<2I", MEMSIZE, top))
    if emmc_root:
        put(syms["exy_emmc_lba"], struct.pack("<I", EMMC_SYSTEM_LBA))
    if emmc_var:
        put(syms["exy_var_lba"], struct.pack("<I", EMMC_USERDATA_LBA))
        put(syms["exy_var_sectors"], struct.pack("<I", EMMC_VAR_SECTORS))

    # disable VXE personalities so the overwritten kext never loads
    info_lo = PRELINK_INFO_VA - start
    for name in DRV_KEXT_MATCH:
        n = img.count(name, info_lo, info_lo + PRELINK_INFO_SIZE)
        assert n == 1, f"{name}: {n} matches in PRELINK_INFO"
        o = img.index(name, info_lo, info_lo + PRELINK_INFO_SIZE)
        img[o:o + len(name)] = b"vxe,disabled"

    # mdevioctl DKIOCGETBLOCKCOUNT computes pages << 12 in 32 bits, which wraps at 4 GiB:
    # use pages * (4096 / sector size) instead.  str.w fp,[r4,#4]; mov.w r0,#0x1000; udiv r0,r0,r1; muls r0,r2; str r0,[r4]
    o = MDEV_COUNT_SITE - start
    assert img[o:o + 16] == MDEV_COUNT_ORIG, img[o:o + 16].hex()
    img[o:o + 16] = MDEV_COUNT_NEW
    o = AMFI_BOOTARG_GATE - start
    assert img[o:o + len(AMFI_BOOTARG_ORIG)] == AMFI_BOOTARG_ORIG
    img[o:o + 2] = bytes.fromhex("00bf")
    o = AMFI_TC_INIT_SITE - start
    assert img[o:o + len(AMFI_TC_INIT_ORIG)] == AMFI_TC_INIT_ORIG
    img[o:o + 4] = struct.pack("<HH", *thumb_bl(AMFI_TC_INIT_SITE, syms["exy_amfi_init_tc"]))
    o = TIMER_INIT_SITE - start
    assert img[o:o + len(TIMER_INIT_ORIG)] == TIMER_INIT_ORIG
    call = struct.pack("<HH", *thumb_bl(TIMER_INIT_SITE, syms["exy_timer_init"]))
    img[o:o + 26] = call + bytes.fromhex("00bf") * 9 + bytes.fromhex("002c00bf")
    o = TBD_OPS - start
    assert img[o:o + 16] == TBD_OPS_ORIG
    img[o:o + 16] = struct.pack("<4I", *(syms[s] for s in (
        "exy_fiq", "exy_get_timebase", "exy_get_decrementer", "exy_set_decrementer")))
    for va, (orig, sym) in HOOKS.items():
        o = va - start
        assert img[o:o + len(orig)] == orig, f"HOOK {va:#x} ({sym}) mismatch: {img[o:o+8].hex()}"
        img[o:o + 8] = bytes.fromhex("dff800f0") + struct.pack("<I", syms[sym])
    for site, (orig, sym) in CALL_HOOKS.items():
        o = site - start
        assert img[o:o + len(orig)] == orig, f"CALL_HOOK {site:#x} ({sym}) mismatch: {img[o:o+4].hex()}"
        img[o:o + len(orig)] = struct.pack("<HH", *thumb_bl(site, syms[sym]))
    for site, (orig, sym, resume) in ENTRY_HOOKS.items():
        o = site - start
        assert img[o:o + len(orig)] == orig, f"ENTRY_HOOK {site:#x} ({sym}) mismatch: {img[o:o+4].hex()}"
        img[o:o + len(orig)] = struct.pack("<HH", *thumb_b_w(site, syms[sym]))
        # Return target is encoded in the stub; check it matches the build.
        assert syms[sym] & 1 == 1, f"{sym} must be Thumb"
    for va, (orig, sym) in VTABLE_HOOKS.items():
        o = va - start
        assert struct.unpack_from("<I", img, o)[0] == orig, f"VT {va:#x} ({sym}) mismatch"
        struct.pack_into("<I", img, o, syms[sym])
    # AppleCLCD / AppleMobileCLCD vtable hooks (same n94 13G36 layout as
    # m0xnu): restore the hardware-touching slots to IOMobileFramebuffer
    # base methods and plug in the SC9830 DISPC0 framebuffer hooks.
    iomfb_vt = 0x80d43700
    for vt_va, s270_orig in ((0x80d6a2f0, 0x80d4beb5),
                             (0x80d6a9e4, 0x80d4d959)):
        clcd_vt = vt_va - start
        assert struct.unpack_from("<I", img, clcd_vt + 270 * 4)[0] == s270_orig, \
            f"AppleCLCD vtable {vt_va:#x} slot270 mismatch"
        for slot in (43, 122, 139, 211, 221, *range(236, 312)):
            src = iomfb_vt - start + slot * 4
            dst = clcd_vt + slot * 4
            img[dst:dst + 4] = img[src:src + 4]
        for slot, val in (
                (90, syms["exy_clcd_start"]),
                (146, 0x80d37099),      # IOMobileFramebuffer::newUserClient
                (262, 0x80d3ceb9),
                (263, 0x80d3ceb9),
                (270, syms["exy_clcd_start_hardware"]),
                (272, syms["exy_clcd_swap_begin"]),
                (275, syms["exy_clcd_verify_swap"]),
                (277, syms["exy_clcd_power"]),
                (278, syms["exy_clcd_s278"]),
                (312, syms["exy_clcd_noop"])):
            struct.pack_into("<I", img, clcd_vt + slot * 4, val)
    if J3_GL:
        # Same slots as m0xnu's --gpu: Apple's driver object stays, its hardware code is never called.
        old, new = b"IMGSGX543GLDriver", b"Mali400GLDriverEX"
        assert len(old) == len(new) and img.count(old, info_lo, info_lo + PRELINK_INFO_SIZE) == 1
        o = img.index(old, info_lo, info_lo + PRELINK_INFO_SIZE)
        img[o:o + len(old)] = new
        sgx_vt, uc_vt = 0x80e012b8, 0x80e01cc4
        for vt, slot, orig, val in (
                (sgx_vt, 90, 0x80df1651, syms["exy_sgx_start"]),
                (sgx_vt, 91, 0x80df26f5, 0x80332409),      # IOService::stop
                (sgx_vt, 146, 0x80df51b1, 0x803397c1),     # IOService::newUserClient
                (uc_vt, 90, 0x80de0a35, syms["exy_mali_uc_start"]),
                (uc_vt, 91, 0x80de0b09, syms["exy_mali_uc_stop"]),
                (uc_vt, 208, 0x80de128d, syms["exy_mali_external_method"]),
                (uc_vt, 218, 0x8036e199, syms["exy_mali_client_memory"])):
            assert val & 1, "must be Thumb"
            o = vt - start + slot * 4
            assert struct.unpack_from("<I", img, o)[0] == orig, f"graphics vtable {vt:#x} slot {slot}"
            struct.pack_into("<I", img, o, val)
    # Resolve original Thumb BL targets of the checkpoint sites from the
    # untouched kernel bytes, then assemble all entry/MMU/checkpoint stubs.
    resolved = []
    for name, site, color, row, pcolor, prow in CHECKPOINTS:
        so = site - start
        h1, h2 = struct.unpack_from("<HH", img, so)
        orig = thumb_bl_target(site, h1, h2)
        assert orig is not None, f"{name}: {site:#x} is not a Thumb BL ({h1:04x} {h2:04x})"
        resolved.append((name, site, orig, color, row, pcolor, prow))
    stubs, ssyms = build_stubs(resolved)
    put(HDR_AREA[0], stubs)

    # Entry checkpoint: first ARM instruction of XNU entry -> paint yellow.
    o = entry - start
    assert img[o:o + 4] == bytes.fromhex("0010a0e3"), \
        f"unexpected entry bytes {img[o:o+4].hex()}"
    struct.pack_into("<I", img, o, arm_b(entry, ssyms["entry_mark"] & ~1))

    # Map the DISPC framebuffer 1 MiB at VA=PA 0x9eb00000 during XNU's
    # early MMU table build (slot r4 + 0x9eb*4, attrs r6 = kernel attrs,
    # strongly ordered/uncached) so the shim can attach its console
    # without ml_io_map and before XNU VM setup.
    o = 0x800c7270 - start
    assert img[o:o + 4] == struct.pack("<I", 0xea000010), \
        f"unexpected MMU-loop branch bytes {img[o:o+4].hex()}"
    struct.pack_into("<I", img, o, arm_b(0x800c7270, ssyms["fb_map"] & ~1))

    # Entry-done checkpoint: replace the final "bx lr" of _start (jump to
    # arm_init) with a branch that paints a green bar and then bx lr.
    o = 0x800c7480 - start
    assert img[o:o + 4] == struct.pack("<I", 0xe12fff1e), \
        f"unexpected entry bx lr bytes {img[o:o+4].hex()}"
    struct.pack_into("<I", img, o, arm_b(0x800c7480, ssyms["entry_done"] & ~1))

    # SC9830 (Cortex-A7) does not implement the Cortex-A9 implementation-
    # defined CP15 c15,c0,{0,1} "power control" and "diagnostic" registers
    # that Apple A5 XNU touches here (mrc/orr/mcr pairs at 0x800c7398..
    # 0x800c73b4); accessing them takes an undefined-instruction exception
    # before the MMU/console are up.  Skip straight to the mrs fp, CPSR at
    # 0x800c73b8 (fp is immediately overwritten there, so no state is lost).
    o = 0x800c7398 - start
    assert img[o:o + 4] == struct.pack("<I", 0xee1fbf10), \
        f"unexpected c15 power-ctrl bytes {img[o:o+4].hex()}"
    struct.pack_into("<I", img, o, arm_b(0x800c7398, 0x800c73b8))

    # Second Cortex-A9 CP15 c15,c0,1 (Diagnostic Register) access, Thumb-2
    # at 0x800be318/0x800be320 (mrc r4,c15,c0,1; bic r4,#0x1100000;
    # mcr r4,c15,c0,1).  This traps as undefined on Cortex-A7 (Run 17
    # decoded vec=1, LR=0x800be31a).  NOP all three; r4 was set to 0 at
    # 0x800be30a and is not read again until overwritten at 0x800be40c.
    o = 0x800be318 - start
    c15_diag = bytes.fromhex("1fee304f24f088740fee304f")
    assert img[o:o + len(c15_diag)] == c15_diag, \
        f"unexpected c15 diag bytes {img[o:o+12].hex()}"
    img[o:o + 12] = b"\x00\xbf" * 6

    # ARM _start stage checkpoints: branch to a stub that replays the
    # replaced 4-byte instruction, paints a bar, and resumes at site+4.
    for name, site, word, nxt, color, row in ENTRY_CHECKPOINTS:
        o = site - start
        assert img[o:o + 4] == struct.pack("<I", word), \
            f"{name}: unexpected bytes at {site:#x}: {img[o:o+4].hex()}"
        struct.pack_into("<I", img, o, arm_b(site, ssyms[name] & ~1))

    # Redirect selected early calls through checkpoint stubs.
    for name, site, orig, color, row, pcolor, prow in resolved:
        o = site - start
        tgt = (ssyms[name] & ~1) | 1
        img[o:o + 4] = struct.pack("<HH", *thumb_bl(site, tgt))

    # NOTE: keep XNU's original high-vector page at 0x800c5000.  Our
    # diagnostic exception decoder (0x81273000) caught what is likely a
    # legitimate kernel zero-fill/COW page fault during bzero of a newly
    # vm_allocate'd page; XNU's own data-abort handler must handle it.

    put(dt_phys, dt)
    put(ba_phys, boot_args(top, dt_phys, len(dt), cmdline))

    info = dict(start=start, top=top, size=len(img), entry=entry,
                dt=dt_phys, dt_len=len(dt), boot_args=ba_phys,
                shim_core=STUB_AREA[0], shim_core_len=len(shim),
                shim_drv=DRV_AREA[0], shim_drv_len=len(drv),
                shim_data=data_phys, shim_data_len=len(shim_data),
                rootdisk=rd_phys if emmc_root else 0,
                mailbox=0, syms=syms)
    return bytes(img), info


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", default=os.path.join(ROOT, "out/xnu_flat.bin"))
    ap.add_argument("--meta", default=os.path.join(ROOT, "out/xnu_meta.json"))
    ap.add_argument("--args", default=f"-v cpus={os.environ.get('J3_CPUS', '1')} debug=0x8 serial=3 "
                                        "cs_enforcement_disable=1 amfi_get_out_of_my_way=1")
    ap.add_argument("--emmc-root", action="store_true",
                    help=f"root md0 on GPT SYSTEM LBA {EMMC_SYSTEM_LBA} (adds rd=md0)")
    ap.add_argument("--emmc-var", action="store_true",
                    help=f"md1 /private/var on GPT userdata LBA {EMMC_USERDATA_LBA}")
    ap.add_argument("--trust-cache", action="append", default=[],
                    help="signed Mach-O or hex CDHash list to load into AMFI")
    a = ap.parse_args()
    assert a.emmc_root or not a.emmc_var, "--emmc-var needs --emmc-root"
    args = a.args + (" rd=md0" if a.emmc_root and "rd=" not in a.args else "")
    img, info = build(args, a.emmc_root, a.emmc_var, a.trust_cache)
    os.makedirs(os.path.dirname(a.o), exist_ok=True)
    with open(a.o, "wb") as f:
        f.write(img)
    import json
    meta = {k: v for k, v in info.items() if k != "syms"}
    meta["syms"] = {k: info["syms"][k] for k in (
        "exy_putc", "exy_timer_init", "exy_aic_read", "exy_aic_write",
        "exy_set_decrementer", "exy_get_timebase", "exy_get_decrementer",
        "exy_fiq", "exy_halt_restart", "exy_md_strategy",
        "exy_emmc_lba", "exy_var_lba", "exy_var_sectors", "exy_tc_head")}
    with open(a.meta, "w") as f:
        json.dump(meta, f, indent=1, default=str)
    print(f"flat image {len(img)} bytes start={info['start']:#x} top={info['top']:#x} "
          f"entry={info['entry']:#x} dt={info['dt']:#x} ba={info['boot_args']:#x}")
    print(f"shim core={info['shim_core']:#x}+{info['shim_core_len']} "
          f"drv={info['shim_drv']:#x}+{info['shim_drv_len']} "
          f"data={info['shim_data']:#x}+{info['shim_data_len']}")
    print(f"sha256={hashlib.sha256(img).hexdigest()[:16]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
