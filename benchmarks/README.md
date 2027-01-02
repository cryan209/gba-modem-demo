# Headless ARM926 DSP benchmark

`arm9_dsp.py` compiles the actual fixed-point demo TX and RX sources for
ARM926EJ-S, then executes both builds in Unicorn's ARM926 instruction model.
The first uses the existing ARM7-compatible multiply sequence; the second
uses ARMv5TE signed halfword MACs on packed I/Q history. No GBA ROM, UI,
DMA, audio-device timing, or target hardware is required.

Run from the repo root with Clang, a host C compiler, ARM GNU binutils and
Python Unicorn installed:

    CC_ARM=/path/to/clang python3 benchmarks/arm9_dsp.py

Results on 2027-01-02 (Clang 23.1.7, -O2; Unicorn 2.1.4; instruction slots,
not hardware cycles):

| Stage | ARM7 kernels | ARM9 halfword MAC |
|---|---:|---:|
| Upstream mapper | 672,811 | 672,811 |
| Upstream waveform TX | 4,347,910 | 3,315,718 |
| Downstream waveform TX | 1,542,220 | 1,542,220 |
| Upstream RX | 3,026,311 | 3,026,311 |
| Downstream RX | 3,190,409 | 3,190,409 |
| Total | 12,779,661 | 11,747,469 |

The workload is approximately two seconds of 56k downstream / 31.2k
upstream data, with RX including B1. The table includes the complete
upstream mapper pass even though the cartridge currently schedules its
work earlier. Both ARM builds reproduce all **33,400** native line samples
exactly (not just their hashes). They both decode 28 upstream CRC-valid
frames containing 7,168 information bytes and 50 downstream frames
containing 12,800 information bytes, matching the established native
payload hashes with no reported decoding errors. The upstream data TX
instruction count falls 23.74%; total count falls 8.08% (6.390 to 5.874
million ARM instructions per nominal data second).

The digital endpoint alone (downstream TX + upstream RX) accounts for
2.284 million instructions per nominal second. This is **not** a direct
comparison with a complete v90d modem: the GBA demo uses a controlled
clean-line profile, known clock/gain constraints, hard rather than soft
trellis decoding, lacks general adaptive echo cancellation/equalization,
and does not execute a complete LAPM/PPP stack. A 400 MHz ARM9's actual
cycles per instruction, memory timings and interrupt cost also need
hardware measurement. For reference, v90d's
[second-core hardware trial](https://github.com/v9x-labs/v90d/pull/177)
reports simultaneous V.90/V.92 calls on a real HT802; the two figures
should not be treated as a like-for-like speedup.

The new halfword MAC instructions are selected only when the compiler
advertises ARM DSP support. The ARM7TDMI ROM is unchanged.
