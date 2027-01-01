#!/usr/bin/env python3
"""Compare the small V.21 receiver with an independent correlation decoder
on a locally captured native v90modem stereo 8 kHz call (no WAVs in Git).

Pass the end time of the V.8 interval, before Phase 2. The independent
decoder detects burst onsets on the original 8 kHz samples; the small
receiver receives only resampled PCM, with no burst boundary markers.
"""
import argparse
import cmath
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import wave

def crc(data):
    value=2166136261
    for x in data:
        value=((value^x)*16777619)&0xffffffff
    return value

def reference(v,ch):
    spans=[]
    for j,x in enumerate(v):
        if abs(x)>512:
            if not spans or j-spans[-1][1]>64:
                spans.append([j,j])
            else:
                spans[-1][1]=j
    frames=[]
    f0,f1=(1850,1650) if ch else (1180,980)
    for a,b in spans:
        bits=[]
        for i in range(round((b-a+1)*300/8000)):
            x=v[a+round(i*8000/300)+2:a+round((i+1)*8000/300)-2]
            def strength(f):
                return abs(sum(s*cmath.exp(2j*math.pi*f*k/8000) for k,s in enumerate(x)))
            bits.append(int(strength(f1)>strength(f0)))
        def octet(pos):
            q=bits[pos:pos+10]
            if len(q)!=10 or q[0]!=0 or q[-1]!=1:
                return None
            return sum(q[k+1]<<k for k in range(8))
        for pos in range(9,len(bits)-19):
            if bits[pos-9:pos]!=[1]*9 or bits[pos]:
                continue
            sync=octet(pos)
            length=8 if sync==0xe0 else 2 if sync==0 and ch==0 else 0
            if length:
                frame=[octet(pos+10*i) for i in range(length)]
                if None not in frame:
                    frames.append(bytes(frame))
    return frames

def resample(v):
    result=[]
    for i in range((len(v)-1)*8192//8000):
        j,r=divmod(i*8000,8192)
        x=(v[j]*(8192-r)+v[j+1]*r)/8192/64
        result.append(max(-127,min(127,round(x)))&255)
    return bytes(result)

def main():
    p=argparse.ArgumentParser()
    p.add_argument("wav",type=Path)
    p.add_argument("receiver",type=Path,help="built test_v21_rx executable")
    p.add_argument("--seconds",type=float,required=True)
    args=p.parse_args()
    with wave.open(str(args.wav),"rb") as f:
        assert f.getframerate()==8000 and f.getnchannels()==2 and f.getsampwidth()==2
        samples=f.readframes(round(args.seconds*8000))
    vals=struct.unpack("<%dh"%(len(samples)//2),samples)
    channels=(vals[::2],vals[1::2])
    frames=[reference(v,ch) for ch,v in enumerate(channels)]
    with tempfile.TemporaryDirectory() as tmp:
        paths=[]
        for ch,v in enumerate(channels):
            path=Path(tmp)/f"{ch}.pcm";path.write_bytes(resample(v));paths.append(path)
        records=subprocess.check_output([str(args.receiver.resolve()),*map(str,paths)],text=True).splitlines()
    for ch,line in enumerate(records):
        lane,bit_count,bit_crc,nbytes,byte_crc,ci,cm,jm,cj=line.split()
        expected=b"".join(frames[ch])
        assert int(lane)==ch and len(expected)>0
        assert int(nbytes)==len(expected) and int(byte_crc,16)==crc(expected),(line,frames[ch])
        assert int(ci)==sum(len(x)==2 for x in frames[ch])
        assert int(jm if ch else cm)==sum(len(x)==8 for x in frames[ch])
        print(f"Channel {ch}: {len(frames[ch])} menus, {len(expected)} exact decoded bytes, CRC {crc(expected):08x}, CI={ci} CM={cm} JM={jm} CJ={cj}")
        print("  Menus:", " ".join(x.hex() for x in frames[ch]))
    assert int(records[0].split()[-1])>=1
if __name__=="__main__":
    main()
