from pathlib import Path
out=['/* Generated variable-length HDLC unstuffing transition table. */',
     'const uint16_t gba_unstuff[6][128] ROM_DATA __attribute__((aligned(4)))={']
for start in range(6):
    row=[0,0]
    for size in range(1,7):
        for word in range(1<<size):
            ones=start;v=n=stuff=error=0
            for k in range(size):
                b=(word>>k)&1
                if b:
                    ones+=1
                    if ones>5:error=1;break
                elif ones==5:
                    ones=0;stuff+=1;continue
                else:ones=0
                v|=b<<n;n+=1
            row.append(0x8000 if error else v|(n<<6)|(ones<<9)|(stuff<<12))
    assert len(row)==128
    out.append('{'+','.join(hex(v) for v in row)+'},')
out.append('};')
out.append('static const uint8_t flag_at[8192] ROM_DATA={')
flags=[next((j+1 for j in range(6) if (x>>j)&255==126),0) for x in range(8192)]
for i in range(0,len(flags),32):out.append(','.join(map(str,flags[i:i+32]))+',')
out.append('};')
Path('hdlc_rx_tables.h').write_text('\n'.join(out)+'\n')
