/* Independent scalar bit source and HDLC encoder. The receiver sees
 * only a signed line sample with a one-symbol echo and bounded noise. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "data_rx.h"
static uint32_t rng=0x9a73e2c1;
static unsigned random32(void){rng=rng*1664525u+1013904223u;return rng;}
static unsigned crcbit(unsigned c,unsigned b){return (c>>1)^(((c^b)&1)?0x8408:0);}
static unsigned scr(unsigned *r,unsigned b){
    unsigned q=(b^(*r>>22)^(*r>>17))&1;*r=((*r<<1)|q)&0x7fffff;return q;
}
static unsigned bits[24000],nb;
static void flag(void){for(unsigned k=0;k<8;k++)bits[nb++]=(0x7e>>k)&1;}
static void stuff(unsigned b,unsigned *ones){
    for(unsigned k=0;k<8;k++){
        unsigned q=(b>>k)&1;bits[nb++]=q;
        if(q){if(++*ones==5){bits[nb++]=0;*ones=0;}}
        else *ones=0;
    }
}
static uint32_t make_frames(unsigned fault,unsigned *bytes)
{
    nb=*bytes=0;uint32_t hash=2166136261u;
    flag();flag();
    for(unsigned f=0;f<3;f++){
        unsigned len=1+random32()%256,ones=0,c=65535;
        for(unsigned j=0;j<len;j++){
            unsigned b=random32()>>24;
            hash=(hash^b)*16777619u;
            for(unsigned k=0;k<8;k++)c=crcbit(c,(b>>k)&1);
            stuff(b,&ones);
        }
        c^=65535;
        if(fault==3&&f==1)c^=1;
        stuff(c&255,&ones);stuff(c>>8,&ones);flag();*bytes+=len;
        if(fault==4&&f==1){ /* explicitly invalid stuffed sequence */
            bits[nb++]=0;for(unsigned k=0;k<7;k++)bits[nb++]=1;bits[nb++]=0;
        }
    }
    unsigned target=((nb+41)/42+1)*42;while(nb<target)flag();nb=target; /* complete frame then idle flags */
    assert(nb<sizeof bits/sizeof *bits);
    return hash;
}
static void source(data_rx_t *r,unsigned data,unsigned fault,int *previous,unsigned *reg,unsigned *sign)
{
    int v[16000];unsigned count=data?nb/7:288;
    assert(count<16000&&count%6==0);
    for(unsigned j=0;j<count;j+=6){
        unsigned d[42];
        for(unsigned k=0;k<42;k++){
            unsigned b=data?bits[j*7+k]:1;
            if(!data&&fault==1&&j==60&&k==1)b=0;
            d[k]=scr(reg,b);
        }
        for(unsigned k=0;k<6;k++){
            unsigned label=0;
            for(unsigned p=0;p<6;p++)label|=d[6+6*k+p]<<p;
            unsigned u=88-label;
            int m=(((u&15)*8+132)<<(u>>4))-132;
            *sign^=d[k];if(!*sign)m=-m;
            int line=m+(*previous>>3);
            *previous=m;
            line+=(int)(random32()%15)-7;
            if(data&&fault==2&&j==108)line=0;
            v[j+k]=line;
        }
    }
    for(unsigned j=0;j<(count*128+124)/125;j++)data_rx_push(r,v[j*125/128]);
}
static void test(unsigned fault)
{
    unsigned bytes;uint32_t hash=make_frames(fault,&bytes);
    data_rx_t r;data_rx_init(&r);
    int previous=0;unsigned reg=0,sign=0;
    source(&r,0,fault,&previous,&reg,&sign);
    if(fault==1){assert(r.failed==1);return;}
    assert(!r.failed&&r.b1_good==2016);
    data_rx_enter(&r);source(&r,1,fault,&previous,&reg,&sign);data_rx_flush(&r);
    if(!fault)assert(!r.failed&&r.frames==3&&r.bytes==bytes&&r.byte_hash==hash&&r.decoded_bits==nb&&!r.bad_frames);
    else assert(r.failed||r.frames!=3||r.byte_hash!=hash);
}
static void check_descramble(void){
    for(unsigned trial=0;trial<16384;trial++){
        uint32_t state=random32()&0x7fffff,ref=state;
        uint8_t labels[7],decoded[7];
        for(unsigned k=0;k<7;k++)labels[k]=random32()>>26;
        data_rx_descramble(&state,labels,decoded);
        for(unsigned k=0;k<7;k++){
            unsigned expected=0;
            for(unsigned j=0;j<6;j++){
                unsigned bit=(labels[k]>>j)&1;
                expected|=(bit^(ref&1)^((ref>>5)&1))<<j;
                ref=(ref>>1)|(bit<<22);
            }
            assert(decoded[k]==expected);
        }
        assert(state==ref);
    }
    puts("16384 independent 42-bit GPC receive frames match scalar decode");
}
int main(void){
    uint32_t seed=rng;check_descramble();rng=seed;
    for(unsigned n=0;n<32;n++)for(unsigned f=0;f<=4;f++)test(f);
    puts("32 independent randomized noisy/echoed data calls: 96 HDLC frames exact; 128 corrupted controls rejected");
}
