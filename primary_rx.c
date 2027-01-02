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
static const uint8_t pp[48] PRIMARY_ROM={
    0,0,0,0,4,5,6,7,0,2,4,6,0,3,6,9,
    4,8,0,4,0,5,10,3,0,6,0,6,4,11,6,1,
    0,8,4,0,0,9,6,3,4,2,0,10,0,11,10,9
};
static const int8_t point[12][2] PRIMARY_ROM={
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
#ifdef GBA_NEGOTIATE
    r->ja_q=r->last_k=r->ja_frames=r->ja_bad=0;
#endif
    for(unsigned i=0;i<66;i++)r->pcm[i]=0;
}
COLD void primary_rx_trn(primary_rx_t *r)
{
    /* New transmitter stage's local nominal symbol boundary, retaining
     * the receiver's actual continuous carrier phase and learned gain. */
    r->mode=1;r->symbol=r->pattern=0;r->next_q=r->t*25+1040;r->scrambler=0;
}
#ifdef GBA_NEGOTIATE
#include "dil_profiles.h"
/* The nominal local Ja window begins at the source's stage boundary.
 * Retain the delayed final TRN symbols, GPa state and carrier phase. */
COLD void primary_rx_ja(primary_rx_t *r)
{
    r->ja_trn_target=dil_profiles[dil_selection].up_trn;
    r->ja_q=r->t*25+1040;r->ja_pos=0;r->ja_frames=r->ja_bad=0;
    r->ja_crc=65535;r->ja_hash=2166136261u;
    r->ja_first_hash=0;r->ja_head[0]=r->ja_head[1]=0;
}
/* Profile 4 Table 12 descriptor is 1260 bits including even fill.
 * The independent framing table specifies CRC inclusion, sync/start/fill.
 * Compare repetitions by their actual decoded pair hash. */
#include "ja_rules.h"
#include "dil_profiles.h"
COLD static void ja_alt_pair(primary_rx_t *r,unsigned b)
{
    const dil_profile_t *d=&dil_profiles[dil_selection];
    unsigned p=r->ja_pos*2;
    r->ja_hash=(r->ja_hash^b)*16777619u;
    /* Validate exact received bits of the prevalidated CRC-bearing descriptor. */
    if(b!=(unsigned)(d->ja[p]|(d->ja[p+1]<<1)))r->ja_bad=1;
    if(++r->ja_pos==d->ja_n/2){
        if(!r->ja_frames)r->ja_first_hash=r->ja_hash;
        if(!r->ja_bad)r->ja_frames++;
        r->ja_pos=0;r->ja_hash=2166136261u;
    }
}
COLD static void ja_finish(primary_rx_t *r)
{
    if(r->ja_crc||((r->ja_head[0]>>18)&255)!=120||
        ((r->ja_head[1]>>3)&127)!=11||((r->ja_head[1]>>11)&127)!=10)r->ja_bad=1;
    if(!r->ja_frames)r->ja_first_hash=r->ja_hash;
    else if(r->ja_hash!=r->ja_first_hash)r->ja_bad=1;
    if(!r->ja_bad)r->ja_frames++;
    r->ja_pos=0;r->ja_crc=65535;r->ja_hash=2166136261u;
    r->ja_head[0]=r->ja_head[1]=0;
}
static void ja_pair(primary_rx_t *r,unsigned b)
{
    if(dil_selection!=4){ja_alt_pair(r,b);return;}
    unsigned p=r->ja_pos,rule=ja_rule[p];
    r->ja_hash=(r->ja_hash^b)*16777619u;
    if((b&((rule>>2)&3))!=(rule>>4))r->ja_bad=1;
    if(p<32)r->ja_head[p>>4]|=b<<((p&15)*2);
    unsigned crc=r->ja_crc;
    if(rule&1)crc=(crc>>1)^(((crc^b)&1)?0x8408:0);
    if(rule&2)crc=(crc>>1)^(((crc^(b>>1))&1)?0x8408:0);
    r->ja_crc=crc;
    if(++r->ja_pos==630)ja_finish(r);
}
#endif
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
#ifdef GBA_NEGOTIATE
        unsigned diff=(k-r->last_k)&3;r->last_k=k;
        if(r->mode==2)k=diff;
#endif
#ifdef GBA_NEGOTIATE
        unsigned pair=0;
#endif
        for(unsigned j=0;j<2;j++){
            unsigned b=(k>>j)&1,bit=(b^(r->scrambler>>22)^(r->scrambler>>4))&1;
            r->scrambler=((r->scrambler<<1)|b)&0x7fffff;
#ifdef GBA_NEGOTIATE
            if(r->mode==2)pair|=bit<<j;
            else
#endif
            if(symbol>=32){if(r->lock&&bit)r->trn_good++;else r->trn_bad++;r->trn_crc=(r->trn_crc^bit)*16777619u;}
        }
#ifdef GBA_NEGOTIATE
        if(r->mode==2)ja_pair(r,pair);
#endif
    }
}
/* Two complex sums packed into one signed-byte MAC. The generated
 * tables bound each independent sum below 32768 at full scale. */
__attribute__((noinline)) static uint32_t filter(const int8_t *x,const uint32_t *f){
    uint32_t a=0;
#if defined(__arm__) && !defined(__APPLE__)
    /* Fetch three consecutive ROM coefficients with one LDM, and put
     * the signed byte in Rs so ARM7 multiply terminates early.
     * Five six-tap iterations plus the final three reduce branch overhead. */
    unsigned groups=5,tmp;
    __asm__ volatile(
        "1:\n"
        ".rept 2\n"
        "ldmia %[f]!, {r4-r6}\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r4, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r5, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r6, %[tmp], %[a]\n"
        ".endr\n"
        "subs %[groups], %[groups], #1\n"
        "bne 1b\n"
        "ldmia %[f]!, {r4-r6}\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r4, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r5, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r6, %[tmp], %[a]"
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
#ifdef GBA_NEGOTIATE
    if(r->ja_q&&r->mode==1&&r->symbol==r->ja_trn_target){
        r->mode=2;r->symbol=0;r->next_q=r->ja_q;
    }
#endif
    if(n<r->next_q)return;
    unsigned frac=n-r->next_q;r->next_q+=64;
    uint32_t a=filter(r->pcm+r->pos,primary_fir[frac]);
    int q=(int16_t)a,i=(int32_t)(a-(uint32_t)q)>>16;
    unsigned p=(phase-primary_center[frac])>>24;
    int c=sine256[(p+64)&255]>>8,s=sine256[p]>>8;
    symbol(r,(i*c+q*s)>>8,(q*c-i*s)>>8);
}

#ifdef GBA_NEGOTIATE
#include "cp_rx.h"
COLD void cp_rx_init(cp_rx_t *r)
{
    r->phase=r->t=r->scrambler=r->pos=r->ones=r->bit_pos=0;
    r->last_i=r->last_q=0;r->next_q=1040;
    r->bad=r->frames=r->rejected=r->first_hash=r->first_header=r->first_rate_mask=0;
    for(unsigned i=0;i<66;i++)r->pcm[i]=0;
}
/* Seek 17 mark bits followed by start zero; after acquisition, apply
 * the Table 14 fixed framing/CRC rules independently of fixture bits. */
static __attribute__((noinline)) void cp_bit(cp_rx_t *r,unsigned b)
{
    unsigned p=r->bit_pos;
    if(!p){
        if(b){if(r->ones<17)r->ones++;return;}
        if(r->ones==17){
            r->bit_pos=18;r->start_bit=34;r->crc=65535;
            r->hash=2166136261u;r->header=r->rate_mask=r->bad=0;
        }
        r->ones=0;return;
    }
    r->hash=(r->hash^b)*16777619u;
    if(p==r->start_bit&&p<=272){
        if(b)r->bad=1;
        r->start_bit+=17;
    }else if(p<289)r->crc=(r->crc>>1)^(((r->crc^b)&1)?0x8408:0);
    else if(b)r->bad=1;
    /* Fixed length supports one shared constellation only. */
    if(b&&((p>=25&&p<=29)||(p>=103&&p<=118)||(p>=120&&p<=135)))r->bad=1;
    if(p<34)r->header|=b<<(p-18);
    if(p>=36&&p<=48)r->rate_mask|=b<<(p-36);
    if(++r->bit_pos==292){
        if(r->crc||r->bad||((r->header>>2)&31)>28)r->rejected++;
        else{
            if(!r->frames){
                r->first_hash=r->hash;r->first_header=r->header;
                r->first_rate_mask=r->rate_mask;
            }
            if(r->first_hash==r->hash)r->frames++;
            else r->rejected++;
        }
        r->bit_pos=r->ones=0;
    }
}
/* CP uses a shortened, centred 25-tap version of the same matched
 * filter. It retains the 33-tap symbol timing and differential decisions. */
static __attribute__((noinline)) uint32_t cp_filter(const int8_t *x,const uint32_t *f){
    uint32_t a=0;
#if defined(__arm__) && !defined(__APPLE__)
    unsigned groups=8,tmp;
    __asm__ volatile(
        "1: ldmia %[f]!, {r4-r6}\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r4, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r5, %[tmp], %[a]\n"
        "ldrsb %[tmp], [%[x]], #1\n"
        "mla %[a], r6, %[tmp], %[a]\n"
        "subs %[groups], %[groups], #1\n"
        "bne 1b\n"
        "ldr r4, [%[f]]\n"
        "ldrsb %[tmp], [%[x]]\n"
        "mla %[a], r4, %[tmp], %[a]"
        : [f] "+&r"(f),[x] "+&r"(x),[a] "+&r"(a),[groups] "+&r"(groups),[tmp] "=&r"(tmp)
        : : "r4","r5","r6","cc","memory");
#else
    for(unsigned k=0;k<25;k++)a+=(uint32_t)(int32_t)x[k]*f[k];
#endif
    return a;
}
void cp_rx_push(cp_rx_t *r,int sample)
{
    uint32_t phase=r->phase;r->phase+=958698057u;
    if(!r->pos)r->pos=33;
    --r->pos;r->pcm[r->pos]=r->pcm[r->pos+33]=(int8_t)sample;
    unsigned n=r->t++*25;
    if(n<r->next_q)return;
    unsigned frac=n-r->next_q;r->next_q+=64;
    uint32_t a=cp_filter(r->pcm+r->pos+4,primary_fir[frac]+4);
    int q=(int16_t)a,i=(int32_t)(a-(uint32_t)q)>>16;
    unsigned p=(phase-primary_center[frac])>>24;
    int c=sine256[(p+64)&255]>>8,s=sine256[p]>>8;
    int ri=(i*c+q*s)>>8,rq=(q*c-i*s)>>8;
    int dot=ri*r->last_i+rq*r->last_q,cross=rq*r->last_i-ri*r->last_q;
    r->last_i=ri;r->last_q=rq;
    /* Clockwise Gray-ordered constellation; differential dot/cross
     * chooses the nearer of four rotations, independent of absolute phase. */
    unsigned k;
    if(dot>=cross&&dot>=-cross)k=0;
    else if(-dot>=cross&&-dot>=-cross)k=2;
    else k=cross<0?1:3;
    uint32_t reg=r->scrambler;
    unsigned bits=k^(((reg>>22)^(reg>>4))&1)^((((reg>>21)^(reg>>3))&1)<<1);
    r->scrambler=((reg<<2)|((k&1)<<1)|(k>>1))&0x7fffff;
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for(unsigned j=0;j<2;j++)cp_bit(r,(bits>>j)&1);

}
#endif
