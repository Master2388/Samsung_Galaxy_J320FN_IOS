# Sound and vibration (batch 3 of M5): what is known, and the plan

State: 25 December 2026, reading only. No sound code has run on the phone yet. Sources: Samsung's public kernel (GPL-2.0, branch 3.10.100: `sound/soc/sprd`, `sprd-sound.dtsi`,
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
- Samsung's volume limits and speaker settings: they are in files of the phone's Android system, not in the kernel. Until they are known: low volume only, since too much can damage a speaker.
- TWRP's own system has Samsung's sound driver running (sound card `sprdphone`, playback device `HiFi`) and a motor switch (`timed_output/vibrator`), seen on 25 December, nothing
  played yet. A short test there would show that the hardware works and which settings Samsung uses, before anything is built for iOS.
- Sound and the resting processor cores (Run 223) and later deep sleep: the clocks must stay on while something plays.
- `tools/sound/sndtest.c` is that test: `list` only reads the controls, `play` plays a quiet 1 kHz tone (24 dB below full) for a second, prints the registers seen meanwhile and puts the
  controls back. It compiles; it has not run on the phone yet.
