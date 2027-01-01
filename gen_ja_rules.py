"""Table 12 receive framing rules for nominal 1260-bit measurement Ja."""
from pathlib import Path
rows=[]
for p in range(0,1260,2):
    cm=fm=fv=0
    for k in range(2):
        i=p+k
        start=i in (17,34) or (i>=51 and (i-51)%17==0 and i<=1241)
        if i<17:
            fm|=1<<k;fv|=1<<k
        else:
            fixed=start or i>=1258 or 26<=i<=33 or i in (42,50) or 64<=i<=67 or 80<=i<=84 or (85<=i<1241 and (i-85)%17 in (8,16))
            if fixed:fm|=1<<k
            if not start and (i<1241 or 1242<=i<=1257):cm|=1<<k
    rows.append(cm|(fm<<2)|(fv<<4))
out=['/* 2-bit CRC mask, fixed-bit mask, fixed-bit value. */',
     '#if defined(__arm__) && !defined(__APPLE__)',
     '#define JA_RULE_STORAGE __attribute__((section(".ewram_init")))','#else','#define JA_RULE_STORAGE','#endif',
     'static const uint8_t ja_rule[630] JA_RULE_STORAGE={']
for i in range(0,len(rows),24):out.append(','.join(map(str,rows[i:i+24]))+',')
out.append('};')
Path('ja_rules.h').write_text('\n'.join(out)+'\n')
