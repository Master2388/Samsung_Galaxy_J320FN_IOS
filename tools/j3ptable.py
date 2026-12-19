#!/usr/bin/env python3
"""SM-J320FN eMMC GPT partition map as read from the device by j3boot M2.

LBAs and sizes are the real values printed on the panel in BRINGUP-LOG Run 3
(photo IMG_1092).  Sector size is 512 bytes.  This module is the single
source of truth for host tools (flashing, rootfs layout, tests).
"""

SECTOR_SIZE = 512

# (name, first_lba, last_lba) inclusive, in GPT entry order.
PARTITIONS = [
    ("SBOOT", 8192, 12287),
    ("SBOOT2", 12288, 16383),
    ("l_fixnv1", 16384, 18431),
    ("l_fixnv2", 18432, 20479),
    ("pm_sys", 20480, 22527),
    ("psudfixnv1", 22528, 24575),
    ("l_ldsp", 24576, 32767),
    ("l_modem", 32768, 65535),
    ("l_gdsp", 65536, 73727),
    ("l_warm", 73728, 81919),
    ("FOTA_SIG", 81920, 83967),
    ("l_runtimenv1", 83968, 86015),
    ("l_runtimenv2", 86016, 88063),
    ("td_runtimenv1", 88064, 90111),
    ("td_runtimenv2", 90112, 92159),
    ("PARAM", 92160, 96255),
    ("efs", 96256, 137215),
    ("prodnv", 137216, 147455),
    ("RESERVED2", 147456, 159743),
    ("KERNEL", 159744, 200703),
    ("RECOVERY", 200704, 241663),
    ("PERSISTENT", 241664, 243711),
    ("PERSDATA", 243712, 262143),
    ("CACHE", 262144, 671743),
    ("SYSTEM", 671744, 4866047),
    ("HIDDEN", 4866048, 4947967),
    ("userdata", 4947968, 15245311),
]

_TABLE = {name: (first, last) for name, first, last in PARTITIONS}

# Never writable by host tooling: bootloaders, modem, calibration/EFS.
PROTECTED = {
    "SBOOT", "SBOOT2", "l_fixnv1", "l_fixnv2", "pm_sys", "psudfixnv1",
    "l_ldsp", "l_modem", "l_gdsp", "l_warm", "FOTA_SIG", "l_runtimenv1",
    "l_runtimenv2", "td_runtimenv1", "td_runtimenv2", "PARAM", "efs",
    "prodnv", "RESERVED2", "PERSISTENT", "PERSDATA",
}

# Partitions our bring-up/milestones may write.
WRITABLE = {"KERNEL", "RECOVERY", "CACHE", "SYSTEM", "HIDDEN", "userdata"}


def part_range(name: str):
    return _TABLE[name]


def part_sectors(name: str) -> int:
    first, last = _TABLE[name]
    return last - first + 1


def part_size(name: str) -> int:
    return part_sectors(name) * SECTOR_SIZE


def part_offset(name: str) -> int:
    return _TABLE[name][0] * SECTOR_SIZE


def main():
    import sys
    if len(sys.argv) > 1:
        name = sys.argv[1]
        if name not in _TABLE:
            raise SystemExit(f"unknown partition {name!r}")
        first, last = _TABLE[name]
        print(f"{name}: first_lba={first} last_lba={last} "
              f"sectors={last - first + 1} bytes={part_size(name)} "
              f"offset=0x{part_offset(name):x}")
        return 0
    print(f"{'name':<16} {'first':>9} {'last':>9} {'sectors':>9} {'size':>12}")
    for name, first, last in PARTITIONS:
        print(f"{name:<16} {first:>9} {last:>9} {last - first + 1:>9} "
              f"{part_size(name):>12}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
