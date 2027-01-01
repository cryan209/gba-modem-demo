#include "primary_rx.h"
extern const int16_t sine256[256];
#if defined(__arm__) && !defined(__APPLE__)
#define PRIMARY_ROM __attribute__((section(".romsymbols")))
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define PRIMARY_ROM
#define COLD
#endif
#include "primary_rx_tables.h"
/* V.34 PP 48-symbol sequence (equation 10-1), unit circle angles
 * represented in 30 degree steps. Independent known training word. */
static const uint8_t pp[48]={
    0,0,0,0,4,5,6,7,0,2,4,6,0,3,6,9,
    4,8,0,4,0,5,10,3,0,6,0,6,4,11,6,1,
    0,8,4,0,0,9,6,3,4,2,0,10,0,11,10,9
};
static const int8_t point[12][2]={
    {64,0},{55,32},{32,55},{0,64},{-32,55},{-55,32},
    {-64,0},{-55,-32},{-32,-55},{0,-64},{32,-55},{55,-32}
};
COLD void primary_rx_init(primary_rx_t *r)
{
    r->phase=r->t=r->symbol=r->pos=r->mode=r->pattern=r->lock=0;
    r->next_q=1040; /* TX delay 10T + RX half length 16 samples */
    r->pp_good=r->pp_bad=r->trn_good=r->trn_bad=0;
    r->fit_i=r->fit_q=r->gain_i=r->gain_q=0;
    r->pp_crc=r->trn_crc=2166136261u;r->scrambler=0;
    for(unsigned i=0;i<66;i++)r->pcm[i]=0;
}
COLD void primary_rx_trn(primary_rx_t *r)
{
    /* New transmitter stage's local nominal symbol boundary, retaining
     * the receiver's actual continuous carrier phase and learned gain. */
    r->mode=1;r->symbol=r->pattern=0;r->next_q=r->t*25+1040;r->scrambler=0;
}
static unsigned slicer(int i,int q){
    unsigned best=0;int score=-2147483647;
    for(unsigned n=0;n<12;n++){
        int v=i*point[n][0]+q*point[n][1];
        if(v>score){score=v;best=n;}
    }
    return best;
}
__attribute__((noinline)) static void symbol(primary_rx_t *r,int re,int im){
    unsigned symbol=r->symbol++;
    if(!r->mode){
        unsigned expected=pp[r->pattern];
        if(++r->pattern==48)r->pattern=0;
        if(symbol>=24&&symbol<72){
            r->fit_i+=re*point[expected][0]+im*point[expected][1];
            r->fit_q+=im*point[expected][0]-re*point[expected][1];
            if(symbol==71){
                r->gain_i=r->fit_i>>10;r->gain_q=r->fit_q>>10;
                r->lock=(r->gain_i*r->gain_i+r->gain_q*r->gain_q)>10000;
            }
        }else if(symbol>=72){
            int i=(re*r->gain_i+im*r->gain_q)>>6,q=(im*r->gain_i-re*r->gain_q)>>6;
            unsigned k=slicer(i,q);
            if(r->lock&&k==expected)r->pp_good++;else r->pp_bad++;
            r->pp_crc=(r->pp_crc^k)*16777619u;
        }
    }else{
        int i=re*r->gain_i+im*r->gain_q,q=im*r->gain_i-re*r->gain_q;
        unsigned k=(i>=0?2:0) ^ (q>=0?(i>=0?0:1):(i>=0?1:0));
        for(unsigned j=0;j<2;j++){
            unsigned b=(k>>j)&1,bit=(b^(r->scrambler>>22)^(r->scrambler>>4))&1;
            r->scrambler=((r->scrambler<<1)|b)&0x7fffff;
            if(symbol>=32){if(r->lock&&bit)r->trn_good++;else r->trn_bad++;r->trn_crc=(r->trn_crc^bit)*16777619u;}
        }
    }
}
/* Two complex sums packed into one signed-byte MAC. The generated
 * tables bound each independent sum below 32768 at full scale. */
__attribute__((noinline)) static uint32_t filter(const int8_t *x,const uint32_t *f){
    uint32_t a=0;
#if defined(__arm__) && !defined(__APPLE__)
    /* Fetch three consecutive ROM coefficients with one LDM, and put
     * the signed byte in Rs so ARM7 multiply terminates early. */
    unsigned groups=11,tmp;
    __asm__ volatile(
        "1: ldmia %[f]!, {r4-r6}\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r4, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r5, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r6, %[tmp], %[a]\n"
        "subs %[groups], %[groups], #1\n"
        "bne 1b"
        : [f] "+&r"(f),[x] "+&r"(x),[a] "+&r"(a),[groups] "+&r"(groups),[tmp] "=&r"(tmp)
        : : "r4","r5","r6","cc","memory");
#else
    for(unsigned k=0;k<33;k++)a+=(uint32_t)(int32_t)x[k]*f[k];
#endif
    return a;
}
void primary_rx_push(primary_rx_t *r,int sample)
{
    uint32_t phase=r->phase;r->phase+=958698057u;
    if(r->pos==0)r->pos=33;
    --r->pos;r->pcm[r->pos]=r->pcm[r->pos+33]=(int8_t)sample;
    unsigned n=r->t++*25;
    if(n<r->next_q)return;
    unsigned frac=n-r->next_q;r->next_q+=64;
    uint32_t a=filter(r->pcm+r->pos,primary_fir[frac]);
    int q=(int16_t)a,i=(int32_t)(a-(uint32_t)q)>>16;
    unsigned p=(phase-primary_center[frac])>>24;
    int c=sine256[(p+64)&255]>>8,s=sine256[p]>>8;
    symbol(r,(i*c+q*s)>>8,(q*c-i*s)>>8);
}
