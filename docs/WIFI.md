# Wi-Fi: what we know and the plan

Started 23 December 2026. **The chip runs its main firmware and signals that it is ready** (from TWRP, see below). It has been sent the radio settings, too. iOS's kernel can switch the chip on, load its first program (Run 187) talk to it over SDIO with our own driver (Run 188), start its main firmware with this phone's radio settings (Run 189), and scan for networks (Run 193); there is no network yet.

## Hardware

| Part | Value | Source |
|---|---|---|
| Chip | Spreadtrum Marlin, SC2331 (Wi-Fi 2.4 GHz; Bluetooth shares it) | device tree, SM-T280 notes |
| Data line | SDIO, controller `0x20400000`, SPI 58, `sprd,sdhost-3.0`: the same type as the storage (`emmc.c`), base clock 96 MHz | device tree |
| Clock delays | write 3, read positive 3, read negative 3 | device tree |
| GPIOs | 97 wake answer, 132 data ready, 133 wake the chip, 30 SDIO ready, 130 reset | device tree, `sdio_dev.c`, `sprd_power_ctl.c` |
| Serial line for the first loader | UART0 at `0x70000000`, 48 MHz (`/dev/ttyS0` in TWRP) | tested 23 December |
| Power | `vddcon` (download), `vddwifipa` (radio amplifier), clock `clk_aux0`; in TWRP `vddcon` and `vddwifipa` are off | device tree, TWRP |
| GPS | a separate Broadcom BCM47520, not part of this chip | TWRP kernel log |

## Start-up of the chip (as done on the Samsung SM-T280 with the same chip)

1. Power on: reset pin low, `vddcon` 1.6 V, `clk_aux0` at 32 kHz; 2 ms later reset pin high.
2. Over a serial line (115200 8N1): handshake, then load `sc2331_fdl.bin` (HDLC frames, CRC-16 0x1021).
3. Over SDIO: ask for the chip number (0x2331xx), load `sc2331_fw.bin`, start it.
4. Send the radio calibration: `connectivity_configure.ini` and this phone's own calibration.
5. Then the chip takes commands: scan, connect, send, receive.

On this phone, too, the calibration is in `prodnv` (`connectivity_calibration.back.ini`) and the address in `efs` (`wifi/.mac.info`); the
calibration is copied to the Mac (never in this repository), the address is not read yet.

**Never commit:** the firmware files (Samsung's), the calibration and the Wi-Fi address (belong to this one phone).

## Step 1: the chip answers (23 December 2026, from TWRP)

`tools/wifi/wcnhello.c` runs from TWRP's temporary memory. It uses Samsung's own power switch, sends `7e` at 115200 baud and always switches off again.

| Moment | Received |
|---|---|
| before power | nothing (5 tries) |
| after power and reset | `55 55 55` |

Proven: the power switch, the reset and this serial line belong to a chip that answers. Still a guess: that `55` is the start-up program's
greeting; the next step (loading `sc2331_fdl.bin`) will show it. This phone's kernel leaves `vddwifipa`, the radio's supply, off at this point.

## Step 2: first program and chip number (23 December 2026, from TWRP)

`tools/wifi/wcnload.c`, again from TWRP's temporary memory, with `sc2331_fdl.bin` (7,288 bytes) of the Samsung tablet SM-T280.

| Moment | Answer |
|---|---|
| `7e 7e 7e` after power on | `55` five times, then version `SPRD3` |
| connect, start (address `0x80000000`, 8 KiB), 8 data parts, end, run | each acknowledged (`0080`) |
| chip number, over SDIO | `0x00233102` |

Proven: the tablet's first program runs on this phone's chip, and SDIO works in Samsung's kernel (`high speed SDIO card at address 8800`).
Not tested: `sc2331_fw.bin`, this phone's calibration, and our own SDIO driver. The `55` bytes come before the greeting; their meaning is not known.

## Step 3a: main firmware (24 December 2026, from TWRP)

`tools/wifi/wcnload.c` with `sc2331_fw.bin` (661,552 bytes, filled up with zeros to `0xc0000`) of the SM-T280.

| Moment | Answer |
|---|---|
| start (address `0x100000`), 6 data parts, end, run | each acknowledged (`0080`) |
| 60 ms after the last answer | the chip raises and lowers its wake line (GPIO 97): Samsung's kernel takes this as "ready" |
| the next 5 s | no message from the chip, no error in the kernel's log |

Proven: the tablet's main firmware starts on this phone's chip.
Not tested: the radio settings, and whether the firmware works with this phone's antenna parts. Samsung's `start_calibration` waits for "ready"
without a limit, so it must only be sent after that signal.

## Radio settings: layout (24 December 2026, on the Mac)

`tools/wifi/rfpack.py` turns the two `.ini` files into the 4096 bytes for the chip, with the table inside Samsung's `download` program:
80 general settings (616 bytes), then 53 calibration values (3008 bytes). Every value of this phone's file has its place and fits.
The table's name `rf_init_num` is spelled `RF_init_num` in the general file, so it stays 0, as with Samsung's program if it compares names exactly.
The general file is the tablet's; whether this model had other values is not known.

## Step 3b: radio settings (24 December 2026, from TWRP)

After the ready signal `wcnload.c` sent `start_calibration`, the 4096 bytes and `end_calibration`; all three writes were taken in full, and in the
next 5 s neither the chip nor the kernel reported an error. The chip does not answer these settings, so that it uses them is not proven; a scan will show it.

## iOS side

m0xnu has a Wi-Fi driver for another chip (BCM4334) but the same iOS kernel: `tools/xnushim/wifi.c`, `wifi_wpa.h` (GPL-3.0). It adds `en0` through
the kernel's network functions, answers the 802.11 requests of `wifid`, and does the WPA2 key exchange itself. That half can be adapted; the chip
half has to be written new after Samsung's GPL driver (`drivers/net/wireless/sc2331`, `drivers/misc/sdiodev`).
`wifid` is switched on since Run 194; `mDNSResponder` and `networkd` with their helpers run since Run 204.

## Steps

1. **Done:** power on, the chip answers on the serial line. No firmware needed. TWRP's kernel has Samsung's own switch for this
   (`/dev/power_ctl`) and the serial line (`/dev/ttyS0`), so this step can be tried from TWRP without a build.
2. **Done:** load the first loader, then the chip number over SDIO (`0x233102`).
3. **Done:** load the firmware and send the calibration.
4. Our own driver in iOS's kernel, up to a list of networks in the log:
   - 4a. **Done (Run 187):** power, first program over the serial line.
   - 4b. **Done (Run 188):** our own SDIO driver, chip number `0x233102`.
   - 4c. **Done (Run 189):** main firmware and radio settings from a file on SYSTEM.
   - 4d. **Done (Run 193):** three scans in a row, 11 networks, no faults; the log gets only the number of networks, channels and signal strength.
5. Wi-Fi in iOS:
   - 5a. **Done (Run 196):** Settings > Wi-Fi lists the networks, and the switch works. It needed `en0` (Run 194), `wifid` without its reconnect loop (Run 195) and a device ID for `configd` (Run 196). Run 197 stopped the same loop in Settings.
   - 5b. **Done (Run 202):** joining a WPA2 network with a password, leaving it, joining again, "incorrect password". Networks that offer WPA2 and WPA3 together are shown to iOS as WPA2 only (Run 201), because iOS 9 gives up on them otherwise. Settings still shows the wheel, not the tick.
   - 5c. iOS's own data goes to and from the chip and iOS gets an IP address (Run 203). **Internet works in apps (Run 204):** Weather and Stocks load their data. Open: Settings shows the wheel and no address, because its helper `SCHelper` is switched off in our image (fix not tested yet), Safari stays black, Maps needs `geod`.

## Sources

- Start-up steps: <https://github.com/luis-ota/sm-t280-headless/blob/HEAD/docs/wifi.md>
- Power switch: `drivers/misc/sprd_dwnload/sprd_power_ctl.c` in both kernel trees below
- Driver: <https://github.com/ne0z/tizen_kernel_sc9830> (`sc2331`), <https://github.com/razkal1/android_kernel_samsung_j3xnlte> (`sdiodev`)
- iOS side: <https://github.com/square3ang/m0xnu>
