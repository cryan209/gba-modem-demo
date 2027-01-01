/* Separate source: actual 8 kHz native calls, and corruption applied
 * before the monitor FIR, never to the receiver's descriptor. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "dil_rx.h"
#include "protocol_fixture.h"
static int linear(uint8_t c)
{
    unsigned u=127-(c&127),m=(((u&15)*8+132)<<(u>>4))-132;
    return c&128?(int)m:-(int)m;
}
static void run(const uint8_t *codes,int prev1,int prev2,unsigned fault,
                dil_rx_t *r)
{
    int8_t samples[DIL_SAMPLES];
    dil_rx_init(r);
    for(unsigned j=0;j<DIL_SAMPLES;j++){
        uint8_t c=codes[j];
        if(fault==1)c&=128; /* destroy dynamic range: constant loud code */
        if(fault==2&&j>=100*66&&j<101*66&&(c&127)!=127)c=(c&128)|23;
        if(fault==3)c^=128; /* invert sign sequence */
        if(fault==4&&j>=110*66&&j<111*66)c=(c&128)|127;
        if(fault==5&&j>=90*66&&j<91*66)c=codes[j-66];
        int v=linear(c);
        int x=(v+6*prev1+prev2)>>3;
        int q=((x<0?-x:x)+128)>>8;
        samples[j]=fault==6?0:x<0?-q:q;
        prev2=prev1;prev1=v;
    }
    for(unsigned j=0;j<(DIL_SAMPLES*128+124)/125;j++)
        dil_rx_push(r,samples[j*125/128]);
}
static void native(const char *path,unsigned start)
{
    static uint8_t bytes[250000];FILE *f=fopen(path,"rb");assert(f);
    unsigned n=(unsigned)fread(bytes,1,sizeof bytes,f);fclose(f);
    assert(start>=2&&start+DIL_SAMPLES<=n);
    const uint8_t *c=bytes+start;
    unsigned j=0;
    /* Direct raw DS0 observations independently verify all sign, reference,
     * and magnitude positions; no speaker quantization at this test point. */
    for(unsigned seg=0;seg<DIL_TRAIN_N;seg++){
        unsigned train=DIL_TRAIN[seg];
        for(unsigned k=0;k<(DIL_H[train>>4]+1u)*6u;k++,j++){
            unsigned u=127-(c[j]&127),positive=c[j]>>7;
            assert(u==(DIL_TP[k%DIL_TP_N]?train:0));
            assert(positive==DIL_SP[k%DIL_SP_N]);
        }
    }
    assert(j==DIL_SAMPLES);
    dil_rx_t r;
    run(c,linear(c[-1]),linear(c[-2]),0,&r);
    assert(r.symbols==DIL_SAMPLES&&r.good==120&&!r.bad&&r.exact==65&&r.ambiguous==55);
    printf("%s: %u raw DS0 codewords verified, received %u unique/%u ambiguous magnitude ranges, CRC %08x\n",path,j,r.exact,r.ambiguous,r.range_crc);
    for(unsigned fault=1;fault<=6;fault++){
        run(c,linear(c[-1]),linear(c[-2]),fault,&r);
        assert(r.bad&&r.good<120&&r.symbols==DIL_SAMPLES);
        printf("  corruption %u: %u good, %u rejected\n",fault,r.good,r.bad);
    }
}
int main(void)
{
    native("reference/v90-answerer.ulaw",86312);
    native("reference/v92-answerer.ulaw",77488);
    return 0;
}
