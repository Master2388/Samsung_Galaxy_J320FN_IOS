# Sound and vibration (batch 3 of M5): what is known, and the plan

State: 25 December 2026. Samsung's driver has been tried in TWRP (below); steps 1 and 2 of the plan, motor and speaker, work from our own kernel since Runs 230 and 231; iOS itself does not use them yet. Sources: Samsung's public kernel (GPL-2.0, branch 3.10.100: `sound/soc/sprd`, `sprd-sound.dtsi`,
the J3's device tree rev05) and the iOS 9.3.5 kernel of this port.

## The phone's hardware

| Part | Where | Notes |
|---|---|---|
| VBC, the mixer in the main chip | `0x40020000` | 16 bit samples; separate inputs for left and right (`VBDA0` +0, `VBDA1` +4); equalizer and limiter in front of the output |
| Codec, digital half | `0x40000000` | sample rate, mute; 8 to 96 kHz, 44.1 kHz is Samsung's normal rate |
| Codec, analog half | inside the power chip SC2723, over the same bus as battery and buttons | supplies, converters, amplifiers for speaker, earpiece and headphones, microphones |
| Speaker | the codec's own amplifier (`PA`), left output (`AOL`) | no separate amplifier chip in the device tree |
| DMA | `0x20100000` | feeds the mixer; one channel each for left and right |
| Vibration motor | power chip, supply `vddvibr` (register `0x400388f8`), 1.2 to 3.76 V, normally 3.0 V | on or off, nothing else |

Order for the speaker in Samsung's driver: supplies (VB, reference, common voltage, VBO), digital half on and reset, sample rate, converters, mixer, amplifier supply with over-voltage limit,
20 ms wait against a pop, amplifier on, then start the data.

## iOS's side

- `IOAudio2Family` and the class `IOAudio2Device` with its connection for programs (`IOAudio2DeviceUserClient`) are in the kernel. Apple's drivers for its own chips are too, but do not fit this hardware.
- `mediaserverd`, `mediaremoted` and the other media services are switched off since the first runs, because `mediaserverd` crashed again and again without sound hardware.
- Alarms, timers, volume buttons and the Music app wait for these services.

## Plan, each step in its own build

1. **Vibration motor**: only one supply; tests the way to the power chip. A short, limited pulse.
2. **Speaker without iOS**: the kernel itself plays a short, quiet tone. Proves the codec, mixer and DMA.
3. **A sound device for iOS**: our own `IOAudio2Device` with one output, 44.1 kHz.
4. **`mediaserverd` on**: with a way to switch it off again if it crashes in a loop.
5. Volume buttons, alarm and timer sounds, the Music app.
6. Headphones (with detection), earpiece, microphone.

## Open questions

- What `mediaserverd` asks an `IOAudio2Device` for, and whether it accepts a device that is not Apple's.
- Samsung's volume limits and speaker settings: they are in files of the phone's Android system, not in the kernel. The public `tiny_hw.xml` for this phone sets the speaker to step 10 (+6 dB) by default; the table for each volume step (`audio_para`) is not understood yet. Until the limits are known: low volume only, since too much can damage a speaker.
- TWRP's own system has Samsung's sound driver running (sound card `sprdphone`, playback device `HiFi`) and a motor switch (`timed_output/vibrator`), seen on 25 December, nothing
  played yet. A short test there would show that the hardware works and which settings Samsung uses, before anything is built for iOS.
- Sound and the resting processor cores (Run 223) and later deep sleep: the clocks must stay on while something plays.

## Test in TWRP, 25 December

- `tools/sound/sndtest.c` (`list`, `accepts`, `play`) played a quiet 1 kHz tone through Samsung's driver without an error, but it was not heard. The registers below show the whole way to the speaker switched on and data
  flowing (left converter, `DACL_AOL`, `AOL_EN`, amplifier, both DMA inputs). The tone was only 2,000 of 32,767 at its peak, 24 dB below full, so it may just have been too quiet (guess). `level=4` is 12 dB louder.
- The motor took pulses of 300 ms (`timed_output/vibrator`), but nothing was felt. The supply did switch on: `VIBR_CTRL0` (power chip 0x8f8) read `0x00d2`, the off bit (8) clear. Perhaps too short (guess); next
  try is one second. Samsung's driver does nothing else than clear bits 8 and 9 there, after setting bit 5 of `RTC_CLK_EN` (0x808) and the voltage `0xd2` once.
- The playback device takes 16 bit, one or two channels, 8 to 96 kHz, blocks of 160 frames, at most 5,280 stereo frames in all: Samsung keeps the sound buffer in the chip's small internal memory.
- Controls used: `Speaker Function` 1, `SPKL Mixer DACLSPKL Switch` 1, `SPKL Playback Volume` 8 (0 dB; 3 dB a step), `DACL`/`DACR Playback Volume` 7 (0 dB). `Inter PA Config` was 19.
- **Never read `/proc/asound/sprdphone/aud-glb`:** Samsung's code frees that memory wrongly (`devm_kzalloc`, then `kfree`). The kernel's memory was damaged and the phone restarted into TWRP. The tool no
  longer reads it.

Registers while the tone played (codec digital half from `0x40000000`; analog half in the power chip; mixer without its data inputs, from +0x10):

```
sprd-codec.37 digital part
0x0000 | 0x0001 0x0000 0x0780 0x03f2
0x0010 | 0x0100 0x0008 0x0000 0x0120
0x0020 | 0x0000 0x0000 0x0000 0x0003
0x0030 | 0x0000 0x0018 0x9999 0x0001
sprd-codec.37 analog part
0x0000 | 0xab10 0xfc81 0xb400 0x473c
0x0010 | 0x1070 0xe000 0x0000 0x0900
0x0020 | 0x44e8 0x9050 0x0004 0x2000
0x0030 | 0x0000 0x2000 0x0000 0x0000
0x0040 | 0x2080 0x4800 0x8000 0x0000
0x0050 | 0x6780 0x6780 0x0000 0xee1e
0x0060 | 0x0000 0x0000 0x0300 0x4300
0x0070 | 0x04d8 0x1000 0x00c0 0xffff
0x0080 | 0x0000 0x0000 0x0000 0x2200
0x0090 | 0x69a0 0x2100 0x0000 0x4000
0x00a0 | 0x0000 0x0000 0x0000 0x0000
mixer 0x40020000
00009f00 00000000 0000e000 00000000
00002525 00000000 00000000 00000000 00000000 00000000 00000000 00004000
00000000 00001818 00000d7f 000001e0 00002000 000004fe 0000001f 0000ffe2
00007fff 0000028c 00000010 000004dd 00000000 00000062 00000183 00000183
00000000 00001818 00001818 00000000 00000000 00000000 00000000 00000044
00000000 00000000 0000000c 00000000 00000000 00000000 00000000 00001330
00000000 00000000 00000003 00000000 00000000 00000000 00000000 00000000
00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000
```

## Second test in TWRP, 25 December

- **The motor works:** three pulses of one second were felt. The same register steps can go into our kernel.
- Three louder tones (`level=4`, 12 dB below full) played without an error, with the same registers as above, and **were heard: the speaker works**. So the register values above are a working example for our own driver.
- The number of the sound card changes from start to start (2, then 3); `sndtest` now follows `/proc/asound/sprdphone`.
- Samsung's `daclspkl_set` has no `return`, so setting `SPKL Mixer DACLSPKL Switch` gives a random number back. It works all the same; `sndtest` ignores it.

## Step 2 in detail: a beep from our own kernel (works since Run 231, 25 December: the beep was heard, clean)

Order, from Samsung's `sprd-codec.c`, `sprd-audio-power.c`, `vbc.c` and `__sprd_audio_sc8835l.h` (this phone's chip family). Registers are named as there.

1. **Power chip side on:** `ARM_MODULE_EN` audio bit, `AUD_SLP_CTRL` = 0, reset of the analog half (10 us); then the 6.5 MHz and interface clocks, the audio RTC clock and the crystal.
2. **Supplies, one after the other:** VB, reference (BG), its current (BG_IBIAS), common voltage (VCM) and its buffer, VBO.
3. **Main chip side on:** `BIT_AUD_EB` and `BIT_AUDIF_EB` in `APB_EB0`, `SINDRV_ENA`, reset of both; mute enable off, 44.1 kHz, `AUD_DAC_SDM` = 0x19999.
4. **Mixer:** `VBC_CTRL` to the application processor, reset, `BIT_VBC_EB`; blocks of 160 frames; both buffers filled with silence.
5. **Way to the speaker:** converter clock, left converter, `DACL_AOL`, `AOL_EN`, gain. Then the amplifier: 3.6 V supply step, over-voltage limit 4.35 V, 20 ms wait against a pop, `PA_EN`.
6. **Data:** 16 bit samples to `VBDA0` and `VBDA1` over two DMA channels, a block for each request, in a ring.
7. **Off again in the opposite order.** Always, also after an error, so that the amplifier never stays on.

Checks built in: a time limit for every wait; the values are compared with those read while Samsung's driver played (above); peak level at most 12 dB below full, the level heard in TWRP; one beep of half a second.

Main risks: a wrong clock bit in `APB_EB0` or `VBC_CTRL` can stop other hardware, so only single bits are set and cleared through the chip's set and clear addresses; reading a part
without its clock hangs the processor, so each clock is switched on and checked before the part is touched.

Values found for this chip: requests 29 (left) and 30 (right); channels 24 and 25, the first with all registers, at `0x20101000` + 0x40 each; one block of 22,080 samples instead of a ring. In
`APB_EB0`: mixer bit 19, codec 18, link 17; in `APB_RST0` one bit higher each; `VBC_CTRL` bits 4 to 19 = 0 give the mixer to the application processor.

## Step 3 in detail: a sound device for iOS (plan, 25 December; 3a done in Run 232, 3b: device accepted in Run 234, played through in Run 235, real samples in Run 236; 3c done in Run 237: iOS is heard; 3d started with Run 238, built)

Read from iOS 9.3.5's own files. Marked where it is a guess.

**The way in: a plug-in instead of a kernel driver.** CoreAudio loads plug-ins named `.pdev` from `/Library/Audio/Plug-Ins/HAL`. Bluetooth, AirPlay and a dummy device (`NullHALPlugin`, 35 KB) are
built like this. The dummy shows what is needed: 15 functions named `PhysicalDevicePlugIn_…`, one device, one stream and one data source. This replaces the plan of adding an `IOAudio2Device` to
Apple's kernel framework: less to imitate, and a mistake stops one program instead of the phone.

**What iOS looks for.** `VirtualAudio.plugin` makes the volume, routes and mixing, and recognises hardware by the name (UID) of the device: `Codec` is the main one; `Baseband Voice`, `HighlandPark`,
`Speaker`, `Reference` and `Actuator` (vibration) are others. Its list of models includes N94, the iPhone 4s that this port reports. So our device has to be called `Codec`. It must have an input stream as well, or it is refused (Run 233), and the microphone's port comes from the source name `imic`. CoreAudio starts it by setting `goin` to 1; an error there means that nothing plays (Run 234). The samples come as the last argument of `WriteToStream`, in CoreAudio's buffer; the acquire and release functions are never called (Run 235).

- It looks for ports for speaker, receiver, headset and microphone. A wrong number of ports is only logged.
- `Could not locate codec device` in the lookup is only logged too, but other places give up with an error when there is no codec or no default microphone.
- What made `mediaserverd` abort in the early runs: an old crash report shows camera software (`HDR.videoprocessor`), not the missing codec. In Run 232 it ran for three minutes without a crash.

**The way of the sound (Run 237):** the plug-in gives each piece to our kernel with a call of the graphics service, and the kernel plays a ring. The first idea, not used: the plug-in and our kernel share a ring of memory. The graphics driver already maps such memory into programs (`MALI_CMD_MAP_VA`). The kernel plays the ring with
the code of Run 231, repeating instead of once, and publishes how far it is, which the plug-in reports as its clock. Open: whether `mediaserverd` may use the graphics driver's connection.

| Part | What | Done when |
|---|---|---|
| 3a | start `mediaserverd` once, a minute after the lock screen, without automatic restarts, and keep its crash report | we know why it stops, or it stays up |
| 3b | our plug-in with the device `Codec`, silent, counting the samples it is given | `mediaserverd` stays up and accepts the device |
| 3c | samples go to the speaker; volume limited at first | a system sound is heard |
| 3d | allow SpringBoard to use the sound service again (switched off since Run 148), then volume buttons, ringer sounds, timer and alarms, Music | each checked on the phone |
| 3e | vibration for alerts through `Actuator` or the motor directly | an alert vibrates |

Safety: automatic restarts stay off until 3b has worked for a whole run, because the restarts were what flooded the start in Run 69 (3a: `tools/iosbin/j3mediad.c` adds the service while iOS runs and removes it).
The amplifier's limits from Run 231 stay in the kernel, so a plug-in cannot go around them.

