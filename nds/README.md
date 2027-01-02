# Baud Modem for Nintendo DS

Native NTR homebrew, not a GBA-mode wrapper. The ARM946E-S runs the
existing fixed-point V.90 local-loop transmitter and receivers. The
ARM7TDMI clocks two looping signed 8-bit PCM channels at approximately
8192 Hz, with caller left and answerer right. The ARM9 fills a shared
4,096-sample stereo ring with a 1,024-sample lead; it does not replay
a recorded call. Each screen uses its own 256x192 16-bit bitmap.
A hardware division operation is used by the ARM9 panel. No 3D
engine is needed.

The front-end starts a local call when the ROM boots. A dials, B
hangs up, and L/R select one of the five DIL profiles while idle.
The top panel shows the two transmitted stages and receive training
qualifiers. The lower screen displays only actually recovered,
CRC-valid HDLC information bytes, the frame counts, and hashes.
Both data directions must match independent reference hashes before
the panel reports CALL VERIFIED.

This remains the receiver-gated local V.90 demonstration: some
later training sequences are scheduled and the source payload is
deterministic. It is not the complete Linux/SpanDSP modem engine
and does not use the DS microphone or a telephone line. It does not
claim hardware timing until tested on a physical DS.

## Build

Install Clang with ARM bare-metal support, GNU ARM EABI binutils
(`arm-none-eabi-ld`, `arm-none-eabi-objcopy`) and devkitPro's
open-source [ndstool](https://github.com/devkitPro/ndstool).
From the repository root:

```sh
make nds CC_ARM=clang NDSTOOL=ndstool
```

The ROM is `build/nds/baud-modem.nds`. The two ELFs and link maps
are retained beside it. The homebrew header uses a 0x200-byte header
and game code ####; no BIOS or commercial game image is needed.
This separate target does not alter any GBA build or audio overlay.
The ARM9 links the shared DSP routines directly into main RAM, so the
GBA's training-code overlays are not copied/replaced; the larger
queues fit there. Its executable and writable state together consume
about 490 KiB, plus the explicitly reserved stereo audio ring and
stack. The ARM7 program occupies less than 1 KiB.

## Emulator test

With a local [DeSmuME libretro core](https://github.com/libretro/desmume)
built for the host:

```sh
python3 nds/test_libretro.py /path/to/desmume_libretro.dylib \\
  build/nds/baud-modem.nds --redial --frames 3000
```

The test boots both CPUs, takes video snapshots, captures actual
stereo audio and checks a shared-RAM test mailbox. It waits for the
audio lead to drain, changes to the next DIL profile with R, and
redials with A without resetting either CPU. The default call's
live 8-bit speaker sample hash is `c5a79321`, matching the GBA
v0.36.0 call; both directions must recover 28 upstream (7168 bytes,
`fcdeb911`) and 50 downstream frames (12800 bytes, `42452ac5`).

Verified with DeSmuME libretro git 0755069 on macOS: two calls
(default profile 4 and profile 0) passed with 39,936 bytes of
actual decoded payload, no underruns or missed upstream TX frames.
The emulator's bus-clock timer measured about 13–14% mean and
41% peak DSP work per 32-sample block. This excludes panel drawing
and busy polling and is not silicon CPU utilisation or battery-life
measurement. The ARM7 owns actual DS sound playback; the host test
captures both channels rather than synthesizing audio itself.

Hardware register reference: [GBATEK](https://dswifi.akkit.org/info/gbatek.htm)
(DS video, timers, sound, maths, and power management).
