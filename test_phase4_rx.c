#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "phase4_rx.h"
static unsigned rng=0xf473291;
static unsigned random32(void){rng=rng*1664525u+1013904223u;return rng;}
static unsigned crcbit(unsigned crc,unsigned bit){return (crc>>1)^(((crc^bit)&1)?0x8408:0);}
static void mp_make(uint8_t *b,unsigned drn,unsigned mask,unsigned ack)
{
    memset(b,0,96);
    for(unsigned k=0;k<17;k++)b[k]=1;
    for(unsigned k=0;k<4;k++)b[24+k]=(drn>>k)&1;
    b[33]=ack;
    for(unsigned k=0;k<13;k++)b[36+k]=(mask>>k)&1;
    unsigned c=65535;
    for(unsigned n=17;n<68;n+=17)
        for(unsigned j=1;j<=16;j++)c=crcbit(c,b[n+j]);
    for(unsigned j=0;j<16;j++)b[69+j]=(c>>j)&1;
}
static int magnitude(unsigned u){return (((u&15)*8+132)<<(u>>4))-132;}
static int raw(uint8_t c){int v=magnitude(127-(c&127));return c&128?v:-v;}
/* Independent source uses bit-by-bit scrambler and linear filter, with
 * a held 8000Hz sample at the monitor's 8192Hz clock. */
static void push(phase4_rx_t *r,const int *v,unsigned len,int *p1,int *p2,unsigned mute)
{
    int8_t y[16000];assert(len<16000);
    for(unsigned k=0;k<len;k++){
        int level=(v[k]+6*(*p1)+*p2)>>3;
        unsigned a=((level<0?-level:level)+64)>>7;
        if(a>127)a=127;
        y[k]=mute?0:level<0?-(int)a:(int)a;
        *p2=*p1;*p1=v[k];
    }
    for(unsigned k=0;k<(len*128+124)/125;k++)phase4_push(r,y[k*125/128]);
}
static void test(unsigned fault)
{
    const unsigned total[6]={72,24,1200,192,192,12};
    phase4_rx_t r;phase4_init(&r,total);
    int p1=500,p2=-300;
    unsigned reg=0,sign=0,drn=2+random32()%13,mask=(random32()&8191)|1;
    uint8_t bits[96],alt[96],a[12];
    int v[1200];
    for(unsigned m=0;m<7;m++){
        if(m)phase4_enter(&r);
        unsigned n=m==6?2:total[m];
        if(m<2){
            for(unsigned j=0;j<n;j++)v[j]=((j%6<3)^(m==1&&fault!=2))?magnitude(80):-magnitude(80);
        }else if(m==6){for(unsigned j=0;j<n;j++)v[j]=magnitude(72);}
        else{
            mp_make(bits,drn,mask,m==P4_MPA&&fault!=5);
            mp_make(alt,drn,mask^2,m==P4_MPA);
            if(fault==4&&m==P4_MP)bits[77]^=1;
            for(unsigned j=0;j<n;j+=6){
                for(unsigned k=0;k<12;k++){
                    unsigned p=(j*2+k)%96;
                    unsigned b=m==P4_TRN?1:m==P4_ED?0:(m==P4_MP&&fault==6&&j>=48)?alt[p]:bits[p];
                    if(fault==3&&m==P4_TRN&&j==60&&k==7)b=0;
                    a[k]=(b^(reg>>22)^(reg>>17))&1;
                    reg=((reg<<1)|a[k])&0x7fffff;
                }
                for(unsigned k=0;k<6;k++){
                    sign^=a[k];int mag=magnitude(a[k+6]?72:88);
                    v[j+k]=sign?mag:-mag;
                }
            }
        }
        push(&r,v,n,&p1,&p2,fault==1&&m==P4_RI);
    }
    if(!fault){assert(r.mask==63&&!r.failed&&r.trn_good==2400&&!r.trn_bad&&r.mp_frames==4&&r.mpa_frames==4&&r.drn==drn&&r.rate_mask==mask);}
    else {unsigned want=fault<=4?fault:fault==5?5:4;assert(r.failed==want);}
}
static void native(const char *path,unsigned start,unsigned ri)
{
    static uint8_t d[200000];static int v[16000];FILE *f=fopen(path,"rb");assert(f);
    unsigned n=(unsigned)fread(d,1,sizeof d,f);fclose(f);
    assert(start+ri+30<n&&ri<16000);
    /* Independently verify captured constant magnitude and reversal. */
    for(unsigned j=0;j<ri+24;j++)assert(d[start+j]==(((j%6<3)^(j>=ri))?0xb1:0x31));
    unsigned total[6]={ri,24,12,48,48,12};
    phase4_rx_t r;phase4_init(&r,total);
    int p1=raw(d[start-1]),p2=raw(d[start-2]);
    for(unsigned j=0;j<ri;j++)v[j]=raw(d[start+j]);
    push(&r,v,ri,&p1,&p2,0);phase4_enter(&r);
    for(unsigned j=0;j<24;j++)v[j]=raw(d[start+ri+j]);
    push(&r,v,24,&p1,&p2,0);phase4_enter(&r);
    for(unsigned j=0;j<2;j++)v[j]=raw(d[start+ri+24+j]);
    push(&r,v,2,&p1,&p2,0);
    printf("%s: native Ri %u, bar %u, mask %x failure %u\n",path,r.ri_good,r.bar_good,r.mask,r.failed);
    assert(r.mask==3&&!r.failed&&r.ri_good==ri-2&&r.bar_good==24);
}
int main(void)
{
    for(unsigned k=0;k<32;k++)for(unsigned f=0;f<=6;f++)test(f);
    puts("32 independent Phase 4 parameter sets, 76,800 TRN2 bits, 128 MP and 128 MP-prime frames; 192 negative controls");
    native("reference/v90-answerer.ulaw",94232,1608);
    native("reference/v92-answerer.ulaw",87046,954);
}
