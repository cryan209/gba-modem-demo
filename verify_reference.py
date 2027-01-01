#!/usr/bin/env python3
"""Correlate each actual mGBA speaker channel with its original modem line."""
import array
import json
import math
from pathlib import Path
import wave

root=Path(__file__).resolve().parent
manifest=json.loads((root/'reference/manifest.json').read_text())
prefix=12944

def amp(b):
    c=b^255
    n=(((c&15)*8+132)<<((c>>4)&7))-132
    return (-1 if c&128 else 1)*((n+128)//256)

def corr(x,y):
    mx=sum(x)/len(x);my=sum(y)/len(y)
    xx=sum((a-mx)**2 for a in x);yy=sum((b-my)**2 for b in y)
    return sum((a-mx)*(b-my) for a,b in zip(x,y))/math.sqrt(xx*yy) if xx*yy else 0

for call in manifest['calls']:
    mode=call['mode']
    with wave.open(str(root/'build/compare'/f'{mode}-speaker.wav'),'rb') as w:
        assert w.getframerate()==32768 and w.getnchannels()==2 and w.getsampwidth()==2
        v=array.array('h',w.readframes(w.getnframes()))
    if __import__('sys').byteorder!='little':v.byteswap()
    scores=[]
    for ch,side in enumerate(('caller','answerer')):
        raw=(root/'reference'/f'{mode}-{side}.ulaw').read_bytes()
        line=list(map(amp,raw))
        # Use independent native data-phase signal and search the FIFO/blip
        # delay, rather than matching a precomputed output from the ARM code.
        i0=int((call['connect_s']+.45)*8192)
        # pick 4096 Hz subsampled points but preserve source clock phase
        ids=list(range(i0,i0+4096,2))
        x=[line[i*125//128] for i in ids]
        speaker=v[ch::2]
        base=prefix*4
        best=(-1,None)
        for delay in range(-70,130):
            y=[speaker[base+i*4+delay] for i in ids]
            score=corr(x,y)
            if score>best[0]:best=(score,delay)
        scores.append(best)
        assert best[0]>.86,(mode,side,best)
    print(f"{mode}: independent actual speaker correlation caller {scores[0][0]:.3f} ({scores[0][1]} samples), answerer {scores[1][0]:.3f} ({scores[1][1]} samples)")
