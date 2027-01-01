"""Exact inverse of the nominal 64-level line slicer with ±7 tolerance."""
from pathlib import Path
levels=[(((u&15)*8+132)<<(u>>4))-132 for u in range(25,89)]
t=[0]*(levels[-1]+8)
for u,v in enumerate(levels,25):
    for i in range(v-7,v+8):
        assert not t[i]
        t[i]=(v<<6)|(88-u)
# Exhaustively match the original scalar quantizer on every possible
# residual magnitude of a signed 16-bit sample plus the known echo.
for mag in range(65536):
    a=mag+132
    c=5 if a>=4096 else 4 if a>=2048 else 3 if a>=1024 else 2 if a>=512 else 1
    m=((a>>c)-132+4)>>3
    u=(c<<4)+m
    scalar=0
    if 0<=m<=15 and 25<=u<=88:
        v=((m*8+132)<<c)-132
        if abs(mag-v)<=7:scalar=(v<<6)|(88-u)
    assert scalar==(t[mag] if mag<len(t) else 0)
out=['/* Generated: exact accepted amplitude, packed magnitude and six-bit label. */',
     f'static const uint32_t slice_lut[{len(t)}] ROM_DATA={{']
for i in range(0,len(t),16):out.append(','.join(hex(v) for v in t[i:i+16])+',')
out.append('};')
Path('data_slice_tables.h').write_text('\n'.join(out)+'\n')
