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

# Fast phase transition labels. Each word holds four 8-bit mode-4 pixels.
out=['/* Generated packed data-phase label rows, 4 pixels per word. */',
     'static const uint32_t data_label_rows[2][7][27] __attribute__((section(".romsymbols"),aligned(4)))={']
for label,ink in [('31K TX LIVE',1),('DATA 56K',5)]:
    out.append('{')
    for y in range(7):
        pixels=[]
        for ch in label.ljust(18):
            cols=[int(x,16) for x in glyphs[ord(ch)-32].split(', ')]
            pixels.extend([ink if (c>>y)&1 else 0 for c in cols]+[0])
        words=[sum(pixels[i+j]<<(j*8) for j in range(4)) for i in range(0,108,4)]
        out.append('{'+','.join(hex(v) for v in words)+'},')
    out.append('},')
out.append('};')
Path('data_label_rows.h').write_text('\n'.join(out)+'\n')
