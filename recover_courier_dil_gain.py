"""Derive the Eicon's 12 dB DIL gain/quantizer transfer function.
Pass the directory containing the two independently captured Eicon downstream calls.
Only a 256-entry codeword mapping is saved, not any captured waveform.
"""
from pathlib import Path
import sys,re,math,collections
f=Path('protocol_fixture_3.h').read_text()
def arr(n):return [int(x) for x in re.search(r'\b'+n+r'\[\d+\]=\{([^}]+)',f)[1].strip().rstrip(',').replace('\n','').split(',')]
h,ref,sp,tp,train=map(arr,('DIL_H','DIL_REF','DIL_SP','DIL_TP','DIL_TRAIN'))
codes=bytes((127-(t if tp[j%len(tp)] else ref[t>>4]))|(sp[j%len(sp)]<<7) for t in train for j in range((h[t>>4]+1)*6))
assert len(codes)==13002
def mag(u):return (((u&15)*8+132)<<(u>>4))-132
def model(code):
    u=127-(code&127);a=(mag(u)//4)+132;seg=0
    while a>=256<<seg and seg<7:seg+=1
    q=(seg<<4)|((a>>(seg+3))&15)
    return (127-q)|(code&128)
table={}
for name,off in [('call1-connect-32000.ulaw',98315),('call3-connect-42666.ulaw',98703)]:
    stream=(Path(sys.argv[1])/name).read_bytes()
    capture=stream[off:off+len(codes)]
    # Independently reconstruct the original Eicon's Sd/Sbar and TRN1d.
    trn_start=67367 if name.startswith("call1") else 67683
    sd=bytes((127-(0 if j%6 in (1,4) else 64)) |
             (128 if j%6 in (1,4) or ((j%6<3)^(j>=384)) else 0)
             for j in range(432))
    reg=0;trn=[]
    for _ in range(30000):
        b=(1^(reg>>22)^(reg>>17))&1;reg=((reg<<1)|b)&0x7fffff
        trn.append((127-48)|(b<<7))
    assert stream[trn_start-432:trn_start]==sd
    assert stream[trn_start:trn_start+30000]==bytes(trn)
    print(name,"Sd/Sbar and 30000 TRN1d DS0s exactly matched")
    assert len(capture)==len(codes)
    for src,dst in zip(codes,capture):
        assert table.setdefault(src,dst)==dst
    # An independent quarter-gain linear waveform correlation, before
    # training the measured quantizer. The only deviations are rounding.
    def lin(c):return mag(127-(c&127))*(1 if c&128 else -1)
    x=list(map(lin,codes));y=list(map(lin,capture))
    dot=sum(a*b for a,b in zip(x,y));gain=dot/sum(a*a for a in x)
    corr=dot/math.sqrt(sum(a*a for a in x)*sum(b*b for b in y))
    print(name,off,'gain',gain,'correlation',corr)
    assert .249<gain<.251 and corr>.9998
assert len(table)==234
lut=[table.get(i,model(i)) for i in range(256)]
for name,off in [('call1-connect-32000.ulaw',98315),('call3-connect-42666.ulaw',98703)]:
    assert bytes(lut[c] for c in codes)==(Path(sys.argv[1])/name).read_bytes()[off:off+len(codes)]
out=['/* Eicon digital output gain: exact observed Ucode/sign mapping for 0..116. */',
     '/* Unobserved 117..127 use the nominal quarter-gain G.711 model. */',
     '#if defined(__arm__) && !defined(__APPLE__)',
     '#define COURIER_GAIN_ROM __attribute__((section(".romsymbols")))',
     '#else','#define COURIER_GAIN_ROM','#endif',
     'static const uint8_t courier_dil_gain[256] COURIER_GAIN_ROM={']
out += [','.join(map(str,lut[i:i+16]))+',' for i in range(0,256,16)]
out += ['};']
Path('courier_dil_gain.h').write_text('\n'.join(out)+'\n')
crc=2166136261
for c in codes:crc=((crc^lut[c])*16777619)&0xffffffff
print('Both captures: all 13002 DS0s identical after the measured mapping; CRC %08x'%crc)
