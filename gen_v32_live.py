#!/usr/bin/env python3
"""Generate ROM tables and independent symbol oracles from the native V.32bis reference.

The caller line-bit fixture is recovered by inverting native TX symbol indices
from a real 14.4k native-engine call. It is NOT precomputed PCM or I/Q samples.
The ARM7 must reproduce the original symbol indices using the same B1 seed,
scrambler, differential encoder and eight-state trellis. The answer lane uses
an independent deterministic idle flag stream, not a captured session.
"""
import os
from pathlib import Path
import sys
import re
import math
import hashlib
import json
ROOT = Path(os.environ.get("V90MODEM_ROOT", Path.home()/"v90modem"))
sys.path.insert(0,str(ROOT))
from tools.v32bis_ref.training import generate_conditioning_signal
from tools.v32bis_ref.scrambler import Scrambler, Descrambler
from tools.v32bis_ref.coding import EncoderState,encode_symbol_bits
from tools.v32bis_ref.rate_signal import encode_rate_sequence_bits
from tools.v32bis_ref.constellation import CONSTELLATIONS

here=Path(__file__).resolve().parent
native=here/'reference/v32-live/caller-native-symbols.txt'
idx=list(map(int,native.read_text().split()))
assert len(idx)==8824 and all(0<=x<128 for x in idx)
state_map={'A':0,'D':1,'B':2,'C':3}
# Native trace's transitions, in emitted symbol intervals (zero-based).
# The TX phase trace has 1-based indices for source-internal transitions,
# and state transitions made by RX become live on the following symbol.
# Match conditioning/rate lengths exactly; tone boundaries model the trace.
caller=[('A',160),('C',80),('Z',3745),('S',64),('COND',3600),('R',1712),('E',8)]
answer=[('AC',288),('CA',128),('AC',64),('Z',16),('COND',3600),('R',184),('Z',3641),('COND',1552),('R3',128),('E',8)]
def build(role,events,source=None):
    seq=[];reg=0;diff=0
    for kind,n in events:
        if kind=='COND':
            q=generate_conditioning_signal(role,n-272)
            seq+=list(map(state_map.get,q.symbols));reg=q.trn_final_scrambler_register;diff=state_map[q.final_trn_symbol]
        elif kind in ('R','R3','E'):
            word={'R':0x9ff0,'R3':0x9990,'E':0x999f}[kind]
            assert n%8==0
            for _ in range(n//8):
                e=encode_rate_sequence_bits([(word>>i)&1 for i in range(16)],calling_party=role,initial_diff_state=diff,initial_scrambler_register=reg)
                seq+=e.differential_states;reg=e.final_scrambler_register;diff=e.final_state
        else:
            pat={'A':[0],'C':[3],'AC':[0,3],'CA':[3,0],'Z':[255],'S':[0,2]}[kind]
            seq += [pat[i%len(pat)] for i in range(n)]
    s=EncoderState(diff,0);scr=Scrambler(17 if role else 4,reg)
    data=[];bits=[]
    for j in range(len(idx)):
        if j<128: q=[1]*6
        elif source is not None:
            v=source[j]
            # constellation index packs Q3..Q6, new differential state and Y0
            newdiff=(v>>1)&3
            scrambled=((v>>1)&0x3c)|((newdiff-s.diff_state)&3)
            # Independent inverse of the self-synchronizing scrambler.
            dec=Descrambler(scr.tap,scr.register)
            q=[dec.process_bit((scrambled>>i)&1) for i in range(6)]
            bits+=q
        else:
            q=[(0x7e>>(((j-128)*6+i)&7))&1 for i in range(6)]
        group=sum(scr.process_bit(b)<<i for i,b in enumerate(q))
        e=encode_symbol_bits(14400,group,s);s=e.state;data.append(e.symbol_index)
        if source is not None:assert data[-1]==source[j],(j,data[-1],source[j])
    return seq,data,bits
c,cd,bits=build(True,caller,idx)
a,ad,_=build(False,answer)
def pack(bits):
    return bytes(sum(v<<j for j,v in enumerate(bits[i:i+8])) for i in range(0,len(bits),8))
def crc(seq):
    v=2166136261
    for b in seq:v=((v^b)*16777619)&0xffffffff
    return v
def ary(name,values,typ='uint8_t',width=20):
    rows=[','.join(str(x) for x in values[i:i+width]) for i in range(0,len(values),width)]
    return f'static const {typ} {name}[] = {{\n    '+',\n    '.join(rows)+'\n};\n'
s='/* Generated from native v90modem reference. No PCM samples. */\n'
for rate in (4800,14400):
    values=[int(x) for xy in CONSTELLATIONS[rate] for x in xy]
    assert all(-127<=x<=127 for x in values)
    s+=ary('v32_map_'+str(rate),values,'int8_t')
rrc=(ROOT/'spandsp-master/src/v17_v32bis_tx_rrc.h').read_text()
coeff=list(map(float,re.findall(r'TX_PULSESHAPER_SCALE\(\s*([-+]?\d+\.\d+)f\)',rrc)))
assert len(coeff)==90
s+=ary('v32_rrc',[round(x*16384) for x in coeff],'int16_t',9)
s+='#if defined(__arm__) && !defined(__APPLE__)\n#define V32_ROM __attribute__((section(".romsymbols")))\n#else\n#define V32_ROM\n#endif\n'
s+=ary('v32_caller_bits',list(pack(bits))).replace('v32_caller_bits[] =','v32_caller_bits[] V32_ROM =')
s+=f'#define V32_DATA_SYMBOLS {len(idx)}u\n#define V32_CALLER_STARTUP {len(c)}u\n#define V32_ANSWER_STARTUP {len(a)}u\n'
for name,seq in [('CALLER_TRAIN',c),('ANSWER_TRAIN',a),('CALLER_DATA',cd),('ANSWER_DATA',ad)]:
    s+=f'#define V32_{name}_CRC 0x{crc(seq):08x}u\n'
(here/'v32_fixture.h').write_text(s)
print('startup',len(c),len(a),'data',len(cd),len(ad),'caller bits',len(bits),'native indices',len(idx),'B1 match',cd[:128]==idx[:128])
for name,seq in [('caller training',c),('answer training',a),('caller data',cd),('answer data',ad)]:print(name,hex(crc(seq)))
manifest={'native_symbol_source_sha256':hashlib.sha256(native.read_bytes()).hexdigest(),'native_source_commit':'5e387239949b2e81ca0c1afe3248f6355e427a80','native_symbol_count':len(idx),'native_B1_symbols':128,'caller_startup_events':caller,'answer_startup_events':answer,'caller_startup_crc':f'{crc(c):08x}','answer_startup_crc':f'{crc(a):08x}','caller_data_crc':f'{crc(cd):08x}','answer_data_crc':f'{crc(ad):08x}'}
(here/'reference/v32-live/manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
