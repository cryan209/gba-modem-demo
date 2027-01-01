"""Extract the CRC-bearing Table 12 descriptor from two independent physical Courier captures.
Pass the v90modem courier-ja-3200low/streams directory.
No firmware, recordings or demodulated unrelated data are copied.
"""
from pathlib import Path
import sys,hashlib
p=Path(sys.argv[1])
a=(p/'july-dilgate3-hyp8.bits').read_bytes()[14312:14312+2060]
b=(p/'aug-jastage-hyp8.bits').read_bytes()[14282:14282+2060]
assert len(a)==2060 and a==b and set(a)=={0,1}
def get(pos,n):return sum(x<<i for i,x in enumerate(a[pos:pos+n]))
assert a[:18]==bytes([1]*17+[0])
n=get(18,8);lsp=get(35,7)+1;ltp=get(43,7)+1
assert (n,lsp,ltp)==(197,66,66)
alpha=(lsp+15)//16*17;beta=alpha+(ltp+15)//16*17
end=187+beta+(n+1)//2*17
crc=65535
for i in range(18,end):
    if i==34 or (i>=51 and (i-51)%17==0):continue
    crc=(crc>>1)^(0x8408 if (crc^a[i])&1 else 0)
assert get(end+1,16)==crc and all(v==0 for v in a[end+17:])
print('CRC',hex(crc),'descriptor',end+18,'bits; period',len(a),'bits; SHA256',hashlib.sha256(a).hexdigest())
packed=[sum(x<<j for j,x in enumerate(a[i:i+8])) for i in range(0,len(a),8)]
out=['/* Physical USR Courier V.Everything V.90 Ja descriptor, independently CRC verified. */',
     '#define COURIER_JA_WIRE_BITS 2060',
     'static const uint8_t courier_ja_capture[]={']
out += [','.join('0x%02x'%v for v in packed[i:i+16])+',' for i in range(0,len(packed),16)]
out += ['};']
Path('courier_ja_capture.h').write_text('\n'.join(out)+'\n')
