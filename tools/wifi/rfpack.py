#!/usr/bin/env python3
"""Radio settings of the Wi-Fi chip: two .ini files -> the 4096 bytes that the chip expects.

    python3 -I tools/wifi/rfpack.py download connectivity_configure.ini connectivity_calibration.ini rfpara.bin

The place of every value is read from the table in Samsung's own loading program (`download`), 133 entries of
(name, offset, bytes per value): 616 bytes of general settings, then 3008 bytes of this phone's calibration.
None of these files belong in this repository."""
import re
import struct
import sys

SIZES = (616, 3008)


def tables(elf):
    phoff, = struct.unpack_from('<I', elf, 28)
    count, = struct.unpack_from('<H', elf, 44)
    load = [p for p in (struct.unpack_from('<8I', elf, phoff + 32 * i) for i in range(count)) if p[0] == 1]

    def off(va):
        return next((va - p[2] + p[1] for p in load if p[2] <= va < p[2] + p[4]), None)

    def entry(at):
        name, offset, width = struct.unpack_from('<3I', elf, at)
        at = off(name)
        text = elf[at:elf.find(b'\0', at)] if at is not None else b''
        return (text.decode(), offset, width) if re.fullmatch(rb'\w{2,60}', text) and width in (1, 2, 4) else None

    for start in range(0, len(elf) - 12 * 133, 4):
        first = entry(start)
        if first and first[0] == 'conf_version':
            rows = [entry(start + 12 * i) for i in range(133)]
            if all(rows) and rows[80][0] == 'cali_version' and rows[80][1] == 0:
                return rows[:80], rows[80:]
    raise SystemExit('table not found')


def ini(path):
    values = {}
    for line in open(path, encoding='latin1'):
        line = line.split('#')[0].strip()
        if '=' not in line or line[0] == '[':
            continue
        key, text = line.split('=', 1)
        if key.strip() in values:
            raise SystemExit('twice: ' + key)
        values[key.strip()] = [int(x, 0) for x in (y.strip() for y in text.split(',')) if x]
    return values


def pack(rows, values, size):
    out = bytearray(size)
    for i, (name, start, width) in enumerate(rows):
        end = rows[i + 1][1] if i + 1 < len(rows) else size
        if name not in values:
            print('no value, stays 0:', name)
        for value in values.get(name, []):
            if start + width > end or not -(1 << width * 8 - 1) <= value < 1 << width * 8:
                raise SystemExit('does not fit: ' + name)
            out[start:start + width] = (value % (1 << width * 8)).to_bytes(width, 'little')
            start += width
    return bytes(out)


if __name__ == '__main__':
    general, own = tables(open(sys.argv[1], 'rb').read())
    calibration = ini(sys.argv[3])
    if set(calibration) != {row[0] for row in own} or calibration['is_calibrated'] != [1]:
        raise SystemExit('the calibration is not complete')
    data = pack(general, ini(sys.argv[2]), SIZES[0]) + pack(own, calibration, SIZES[1])
    open(sys.argv[4], 'wb').write(data.ljust(4096, b'\0'))
