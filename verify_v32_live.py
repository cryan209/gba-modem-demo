#!/usr/bin/env python3
"""Compare actual emulated speaker output to the independent native modem.
Training and caller data are tested in multiple windows, not fitted in C.
A single common FIFO delay must explain all selected segments.
"""
import array
import math
from pathlib import Path
import wave
import sys

root=Path(__file__).resolve().parent
prefix=12944
def ulaw(code):
    u=code^255
    m=(((u&15)*8+132)<<((u>>4)&7))-132
    return -m if u&128 else m
def corr(x,y):
    return sum(a*b for a,b in zip(x,y))/math.sqrt(sum(a*a for a in x)*sum(b*b for b in y))
with wave.open(str(root/'build/v32-live/actual-speaker.wav'),'rb') as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(2,2,32768)
    audio=array.array('h',w.readframes(w.getnframes()))
if sys.byteorder!='little':audio.byteswap()
windows=[]
# Caller conditioning, R and native captured data; answer conditioning and R3.
for lane,side,times in ((0,'caller',(6.2,7.6,8.4,9.2)),(1,'answerer',(4.4,5.2,7.8))):
    ref=list(map(ulaw,(root/'reference'/f'v32bis-{side}.ulaw').read_bytes()))
    for t in times:
        start=round(t*8000)
        ix=[prefix+(i*128+124)//125 for i in range(start,start+1600)]
        windows.append((side,t,lane,ix,ref[start:start+1600]))
def scores(delay):
    return [corr(x,[audio[(i*4+delay)*2+lane] for i in ix]) for _,_,lane,ix,x in windows]
# Choose one common delay, to guard against silently changing per-phase timing.
delay=max(range(0,160), key=lambda d:sum(scores(d)))
s=scores(delay)
for (side,t,*_),r in zip(windows,s):
    print(f"{side} {t:.2f}s actual speaker/native reference correlation {r:.4f}")
assert min(s)>0.96,(delay,s)
print(f"All {len(s)} independent windows >0.96, shared FIFO delay {delay} samples at 32768 Hz.")

# Decode actual V.21 waveform via an independent narrowband correlator.
import cmath
menu=bytes.fromhex("e0c10513102a")
total=0
for lane,regions in ((0,((7840,4,bytes.fromhex("00c1"),10),(20160,6,menu,10),(31360,1,bytes(3),0))), (1,((25080,3,menu,10),))):
    f0,f1=(1850,1650) if lane else (1180,980)
    for start,reps,expected,pre in regions:
        bitspec=[1]*pre
        for b in expected:
            bitspec += [0]+[(b>>i)&1 for i in range(8)]+[1]
        for frame in range(reps):
            actual=[]
            for i in range(len(bitspec)):
                pos=frame*len(bitspec)+i
                x=[]
                for k in range(round(pos*8000/300)+3,round((pos+1)*8000/300)-3):
                    index=prefix+((start+k)*128+124)//125
                    x.append(audio[(index*4+delay)*2+lane])
                def strength(f):
                    return abs(sum(a*cmath.exp(2j*math.pi*f*k/8000) for k,a in enumerate(x)))
                actual.append(int(strength(f1)>strength(f0)))
            assert actual==bitspec,(lane,start,frame)
            total+=len(actual)
assert total==780
print("V.21 actual speaker: 780/780 CI/CM/JM/CJ framed bits exact; V.32bis/V.22bis menu.")


# HOLD: independently decode the new receiver-driven call from mGBA's
# speaker, not the internal RX counters. The timestamps only locate the
# dynamically negotiated transmit windows; no expected bits feed decoding.
with wave.open(str(root/'build/v32-live/hold-speaker.wav'),'rb') as w:
    haudio=array.array('h',w.readframes(w.getnframes()))
if sys.byteorder!='little':haudio.byteswap()
hr=array.array('b',(root/'build/v32-live/hold-host.raw').read_bytes())
ci_end,ans_start,ans_end,cm_start,cm_end,cj_end,jm_start,jm_end,c_start,a_start=map(int,(root/'build/v32-live/hold-times.txt').read_text().split())
def hsample(lane,source,delay):
    return haudio[((prefix+(source*128+124)//125)*4+delay)*2+lane]
def hcorr(d):
    scores=[]
    for lane,start in ((0,cm_start+500),(1,ans_start+500),(1,a_start+500),(0,c_start+500),(0,c_start+35000)):
        indices=[prefix+((start+k)*128+124)//125 for k in range(800)]
        scores.append(corr([hr[i*2+lane] for i in indices],[haudio[(4*i+d)*2+lane] for i in indices]))
    return scores
hd=max(range(0,160),key=lambda d:sum(hcorr(d)))
assert min(hcorr(hd))>.96,(hd,hcorr(hd))
def bits_from_speaker(lane,start,nb):
    f0,f1=(1850,1650) if lane else (1180,980)
    out=[]
    for pos in range(nb):
        x=[hsample(lane,start+k,hd) for k in range(round(pos*8000/300)+3,round((pos+1)*8000/300)-3)]
        def strength(f):return abs(sum(a*cmath.exp(2j*math.pi*f*k/8000) for k,a in enumerate(x)))
        out.append(int(strength(f1)>strength(f0)))
    return out
def frame_bits(payload,pre):
    return [1]*pre+[bit for b in payload for bit in [0]+[(b>>i)&1 for i in range(8)]+[1]]
n_total=0
for lane,start,end,bits in ((0,7840,ci_end,frame_bits(bytes.fromhex("00c1"),10)),
    (0,cm_start,cm_end,frame_bits(menu,10)),(0,cm_end,cj_end,frame_bits(bytes(3),0)),
    (1,jm_start,jm_end,frame_bits(menu,10))):
    frames=(end-start)*300//8000//len(bits)
    assert frames>=1
    n_total+=frames*len(bits)
    assert bits_from_speaker(lane,start,frames*len(bits))==bits*frames,(lane,start,frames)
print(f"HOLD actual speaker: {n_total} decoded complete V.8 bits independently, common FIFO delay {hd}, correlations {hcorr(hd)}.")
def energies(lane,start):
    x=[hsample(lane,start+k,hd) for k in range(80)]
    e=sum(a*a for a in x)
    return [abs(sum(a*cmath.exp(2j*math.pi*f*k/8000) for k,a in enumerate(x)))**2/e for f in (600,1800,3000)]
a=energies(0,c_start+100);ac=energies(1,a_start+100)
sc=energies(0,c_start+13400);sa=energies(1,a_start+1900)
assert a[1]>25 and max(a[0],a[2])<3,a
assert ac[0]>8 and ac[2]>8 and ac[1]<3,ac
for v in (sc,sa):assert v[0]>4 and v[1]>10 and v[2]>4,v
print("HOLD actual speaker: independent A/C, AC and both S spectral signatures verified.")
