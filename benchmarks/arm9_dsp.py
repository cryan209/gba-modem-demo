#!/usr/bin/env python3
"""Count ARM926 instructions; not a cycle-accurate timing or ATA test.
Requires unicorn (pip install unicorn), clang, ARM GNU binutils and a host cc.
CC_ARM, CC, LD_ARM, OBJCOPY_ARM and NM_ARM may override the commands.
"""
from pathlib import Path
import os
import shlex
import struct
import subprocess
import tempfile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_BLOCK
from unicorn.arm_const import UC_CPU_ARM_926, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC

ROOT = Path(__file__).resolve().parent.parent
SOURCES = ["benchmarks/arm9_dsp.c", "modem_tones.c", "data_rx.c", "up_qam_rx.c", "up_bits.c"]
FLAGS = ["-O2", "-DGBA_DUPLEX", "-DGBA_NEGOTIATE", "-DGBA_PROFILE=4", "-I."]
ARM_FLAGS = ["--target=arm-none-eabi", "-mcpu=arm926ej-s", "-marm", "-DGBA_AUDIO_DMA",
             "-ffreestanding", "-fno-builtin", "-fno-stack-protector"]
STAGES = ["prepare", "mapper", "tx_up", "tx_down", "hashes", "rx_up", "rx_down"]
DATA = ["mapper", "tx_up", "tx_down", "rx_up", "rx_down"]
EXPECTED = (6387, 0x88e4d553, 7780, 0x6a2ae0bd, 28, 7168, 0xfcdeb911, 0,
            50, 12800, 0x42452ac5, 0, 0xbf2edc63, 0xb30b97bb)

def tool(key, default):
    return shlex.split(os.environ.get(key, default))

def run(*args):
    subprocess.run(args, cwd=ROOT, check=True)

def measure(p, baseline, reference, pcm):
    objects = []
    for source in SOURCES:
        obj = p / (Path(source).stem + ".o")
        flags = ["-DBAUD_ARM9_BASELINE"] if baseline else []
        run(*tool("CC_ARM", "clang"), *FLAGS, *ARM_FLAGS, *flags,
            "-c", source, "-o", str(obj))
        objects.append(str(obj))
    elf, binary = p / "bench.elf", p / "bench.bin"
    run(*tool("LD_ARM", "arm-none-eabi-ld"), "-T", "benchmarks/arm9_dsp.ld",
        *objects, "-o", str(elf))
    run(*tool("OBJCOPY_ARM", "arm-none-eabi-objcopy"), "-O", "binary", str(elf), str(binary))
    syms = {}
    for line in subprocess.check_output([*tool("NM_ARM", "arm-none-eabi-nm"), "-n", str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            syms[fields[-1]] = int(fields[0], 16)
    u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_926)
    u.mem_map(0x10000, 0x200000)
    u.mem_write(0x10000, binary.read_bytes())
    count = 0
    def hook(uc, addr, size, data):
        nonlocal count
        count += size // 4  # all compiled in ARM state
    u.hook_add(UC_HOOK_BLOCK, hook)
    cost = {}
    for name in STAGES:
        count = 0
        u.reg_write(UC_ARM_REG_SP, 0x20fff0)
        u.reg_write(UC_ARM_REG_LR, 0x200000)
        u.emu_start(syms[name], 0x200000, count=100_000_000)
        assert u.reg_read(UC_ARM_REG_PC) == 0x200000, name
        cost[name] = count
        if name == "hashes":
            # B1 + data at 8192 samples/sec, both lanes, before RX mutates up.
            sizes = ((328 + 16384) * 2, (295 + 16393) * 2)
            assert sum(sizes) == len(pcm), (sizes,len(pcm))
            a = bytes(u.mem_read(syms["up"], sizes[0]))
            b = bytes(u.mem_read(syms["down"], sizes[1]))
            assert a+b == pcm, "Native/ARM line samples differ"
    result = struct.unpack("<16I", u.mem_read(syms["result"], 64))
    assert result[:14] == reference[:14] == EXPECTED, (result, reference)
    assert result[14] == 800
    return cost

def main():
    with tempfile.TemporaryDirectory(prefix="baud-arm9-") as scratch:
        p = Path(scratch)
        native = p / "native"
        pcm_path = p / "native.pcm"
        run(*tool("CC", "cc"), *FLAGS, *SOURCES, "-o", str(native))
        reference = tuple(int(s,16) for s in subprocess.check_output([str(native), str(pcm_path)],text=True).split())
        pcm = pcm_path.read_bytes()
        print(f"Native oracle: {len(pcm)//2:,} line samples, 28+50 CRC-valid frames.")
        a = measure(p, True, reference, pcm)
        b = measure(p, False, reference, pcm)
        print(f"{'Stage':16} {'ARM7 kernels':>15} {'ARM9 DSP':>15} {'Reduction':>12}")
        for stage in DATA:
            print(f"{stage:16} {a[stage]:15,d} {b[stage]:15,d} {100*(1-b[stage]/a[stage]):11.2f}%")
        for k,c in [("Baseline",a),("ARM9 DSP",b)]:
            total = sum(c[n] for n in DATA)
            print(f"{k:12}: {total/2e6:.3f} M ARM instructions/sec (nominal two seconds; RX includes B1)")
        print("PASS: both builds match every native line sample and both recovered payload hashes.")
if __name__ == "__main__":
    main()
