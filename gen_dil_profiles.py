"""Runtime DIL descriptors and independent receiver FIR model."""
from pathlib import Path
import re
def read(p):
    f=Path(f'protocol_fixture_{p}.h').read_text()
    def a(n): return [int(x) for x in re.search(r'\b'+n+r'\[\d+\]=\{([^}]+)',f).group(1).strip().rstrip(',').replace('\n','').split(',')]
    return [a(n) for n in ('DIL_H','DIL_REF','DIL_SP','DIL_TP','DIL_TRAIN','JA_BITS','INFO1A')],int(re.search(r'DIL_SAMPLES (\d+)',f)[1]),re.search(r'DIL_NAME "([^"]+)"',f)[1]
out=['/* Generated from the native protocol descriptors. No audio. */']
entries=[]
rows=[]
row_ids={}
gain_text=Path("courier_dil_gain.h").read_text()
gain=[int(x) for x in re.search(r"courier_dil_gain\[256\].*?=\{([^}]+)",gain_text,re.S)[1].strip().rstrip(",").replace("\n","").split(",")]
assert len(gain)==256
def mag(u):return (((u&15)*8+132)<<(u>>4))-132
def quant(x):
    x=x//8
    return -((-x+128)//256) if x<0 else (x+128)//256
def row_values(values):
    key=tuple(values)
    if key not in row_ids:
        row_ids[key]=len(rows)
        vals=[[] for _ in range(256)]
        for u,v in enumerate(values):vals[v+128].append(u)
        # Quantized samples need not uniquely resolve a level: keep the
        # inclusive interval of compatible Ucodes, never invent a point.
        rows.append([(min(v)|(max(v)<<8)) if v else 255 for v in vals])
    return row_ids[key]
def row(a,b):
    return row_values([quant(a*mag(u)+b) for u in range(128)])
def gained(u,sign):
    code=gain[(127-u)|(sign<<7)]
    return mag(127-(code&127))*(1 if code&128 else -1)
def arr(typ,name,vals):
    out.append(f'static const {typ} {name}[] GBA_ROM_SYMBOLS = {{')
    for i in range(0,len(vals),24):out.append(','.join(map(str,vals[i:i+24]))+',')
    out.append('};')
for p in range(5):
    ((h,ref,sp,tp,train,ja,info1a),count,name)=read(p)
    for n,v in zip(('h','ref','sp','tp','train','ja','info1a'),(h,ref,sp,tp,train,ja,info1a)):arr('uint8_t',f'p{p}_{n}',v)
    # Model the signed three-tap filter within each segment, ignoring first
    # two samples because their predecessors are from the previous segment.
    # Two signed coefficients: training and fixed reference magnitude.
    sizes=[]; offset=[]; coeff=[]
    for chord in range(8):
        offset.append(len(coeff))
        size=(h[chord]+1)*6;sizes.append(size)
        for pos in range(size):
            c=r=0
            for delta,w in enumerate((1,6,1)):
                k=pos-delta
                if k<0:continue
                sign=1 if sp[k%len(sp)] else -1
                if tp[k%len(tp)]:c+=sign*w
                else:r+=sign*w
            if p==3:
                # Actual measured DS0 attenuation precedes the monitor FIR.
                # The quantizer rounds positive/negative samples differently.
                coeff.append(row_values([quant(sum(w*gained(u if tp[(pos-delta)%len(tp)] else ref[chord],sp[(pos-delta)%len(sp)]) for delta,w in enumerate((1,6,1)) if pos>=delta)) for u in range(128)]))
            else:
                coeff.append(row(c,r*mag(ref[chord])))
    arr('uint16_t',f'p{p}_coef',coeff);arr('uint16_t',f'p{p}_off',offset)
    cyc=sum(sizes[t>>4] for t in train)
    assert count%cyc==0
    # Captured Courier Ja preamble appeared ~2.23 s after training capture
    # start; use a nominal 2.22 s TRN and Eicon's observed 3.75 s TRN1d.
    # Other full-call profiles retain the established measurement cadence.
    cadence=(7104,30000,13,2,1) if p==3 else (2048,20004,8,4,3)
    entries.append('{{"{}",p{}_h,p{}_ref,p{}_sp,p{}_tp,p{}_train,p{}_ja,p{}_coef,p{}_off,{},{},{},{},{},{},{},{},{},{},{},p{}_info1a}}'.format(name,*([p]*8),len(sp),len(tp),len(train),len(ja),count,len(train)*(count//cyc),*cadence,p))
out.append('const uint16_t dil_bounds[][256] GBA_ROM_SYMBOLS = {')
for values in rows:out.append('{'+','.join(map(str,values))+'},')
out.append('};')
out.append('const dil_profile_t dil_profiles[5] GBA_ROM_SYMBOLS = {')
out.extend(e+',' for e in entries);out.append('};')
Path('dil_profiles.inc').write_text('\n'.join(out)+'\n')
