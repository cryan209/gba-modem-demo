from pathlib import Path
import re
f=Path("font5x7.h").read_text()
glyphs=re.findall(r'\{(0x[\da-f]+, 0x[\da-f]+, 0x[\da-f]+, 0x[\da-f]+, 0x[\da-f]+)\}',f)
assert len(glyphs)==59
out=['/* Generated packed glyph rows, low bit is leftmost pixel. */','static const uint8_t aux_font_rows[59*8] __attribute__((section(".romsymbols")))={']
for g in glyphs:
    cols=[int(x,16) for x in g.split(', ')]
    out.append(','.join(str(sum(((c>>row)&1)<<i for i,c in enumerate(cols))) for row in range(8))+',')
out.append('};')
Path('aux_font_rows.h').write_text('\n'.join(out)+'\n')
