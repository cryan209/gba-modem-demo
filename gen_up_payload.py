"""Generate deterministic HDLC test input, not PCM or receiver data."""
from pathlib import Path
import re
def octet(b): return [(b >> k)&1 for k in range(8)]
def crc16(data):
    c=65535
    for b in data:
        for k in range(8): c=(c>>1)^(0x8408 if (c^(b>>k))&1 else 0)
    return c^65535
def fnv(data):
    h=2166136261
    for b in data: h=((h^b)*16777619)&0xffffffff
    return h
bits=octet(126)*4
payload=bytearray();stuff=0;rng=0x73b91e56
for seq in range(28):
    frame=bytearray()
    for i in range(256):
        rng=(rng*1664525+1013904223)&0xffffffff
        frame.append(rng>>24)
    payload+=frame
    ones=0
    for b in frame+crc16(frame).to_bytes(2,'little'):
        for bit in octet(b):
            bits.append(bit)
            ones=ones+1 if bit else 0
            if ones==5: bits.append(0);ones=0;stuff+=1
    bits+=octet(126)
assert len(bits)<62240
while len(bits)<62400: bits+=octet(126)
bits=bits[:62400]
raw=bytes(sum(bits[i+j]<<j for j in range(8)) for i in range(0,len(bits),8))
Path('up_payload_source.h').write_text('/* Generated packed HDLC input for live and reference transmitters. */\n'
    '#include <stdint.h>\n#if defined(__arm__) && !defined(__APPLE__)\n#define UP_SOURCE_STORAGE __attribute__((section(".romsymbols")))\n#else\n#define UP_SOURCE_STORAGE\n#endif\nstatic const uint8_t up_source[] UP_SOURCE_STORAGE={\n'+
    '\n'.join(','.join(f'0x{x:02x}' for x in raw[i:i+24])+',' for i in range(0,len(raw),24))+'\n};\n')
Path('up_payload_expect.h').write_text('/* Independent source-side reference (tests only). */\n'
    f'#define UP_PAYLOAD_FRAMES 28u\n#define UP_PAYLOAD_BYTES {len(payload)}u\n#define UP_PAYLOAD_HASH 0x{fnv(payload):08x}u\n'
    f'#define UP_PAYLOAD_STUFFED {stuff}u\n#define UP_RAW_HASH 0x{fnv(raw[:7780]):08x}u\n#define UP_RAW_FLAGS {raw[:7780].count(126)}u\n')
# Expected recovered lattice points (not used by the receiver).
fixture=Path("protocol_fixture_4.h").read_text()
coords=[int(x) for x in re.findall(r"-?\d+",fixture.split("UP_DATA_IQ[6400][2] GBA_ROM_SYMBOLS={\n")[1].split("};")[0])]
assert len(coords)==12800
with Path("up_payload_expect.h").open("a") as f:
    f.write(f"#define UP_IQ_HASH 0x{fnv(x&65535 for x in coords[:6387*2]):08x}u\n")
