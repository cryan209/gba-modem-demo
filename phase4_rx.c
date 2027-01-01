#include "phase4_rx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define ROM __attribute__((section(".romtext"),noinline))
#else
#define ROM
#endif
ROM void phase4_init(phase4_rx_t *r,const unsigned total[6])
{
    r->clock=8192;r->history=0;r->stage=P4_RI;r->mode1=r->mode2=P4_END;
    r->y1=r->y2=0;r->mask=r->failed=r->ri_good=r->bar_good=r->trn_good=r->trn_bad=0;
    for(unsigned i=0;i<6;i++)r->total[i]=total[i];
    r->count=r->slot=r->sign=r->dbits=r->mbits=r->frame_pos=0;
    r->scrambler=0;r->trn_crc=r->mp_crc=r->mpa_crc=2166136261u;
    r->ed_good=r->ed_bad=r->mp_frames=r->mpa_frames=r->drn=r->rate_mask=0;
    for(unsigned i=0;i<3;i++)r->frame.words[i]=r->first_frame.words[i]=r->first_prime.words[i]=0;
}
ROM void phase4_enter(phase4_rx_t *r)
{
    r->stage++;r->clock=8192;
}

#ifdef GBA_NEGOTIATE
extern const uint8_t baud_reverse6[64];
#define rev6 baud_reverse6
#else
static const uint8_t rev6[64]={0,32,16,48,8,40,24,56,4,36,20,52,12,44,28,60,2,34,18,50,10,42,26,58,6,38,22,54,14,46,30,62,1,33,17,49,9,41,25,57,5,37,21,53,13,45,29,61,3,35,19,51,11,43,27,59,7,39,23,55,15,47,31,63};
#endif
static unsigned descramble6(phase4_rx_t *r,unsigned bits)
{
    unsigned reg=r->scrambler;
    unsigned out=bits^rev6[((reg>>17)^(reg>>12))&63];
    r->scrambler=((reg<<6)|rev6[bits])&0x7fffff;
    return out;
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romsymbols")))
#endif
static const uint16_t crc4[16]={0x0,0x1081,0x2102,0x3183,0x4204,0x5285,0x6306,0x7387,0x8408,0x9489,0xa50a,0xb58b,0xc60c,0xd68d,0xe70e,0xf78f};
static unsigned crcbyte(unsigned crc,unsigned b)
{
    crc^=b;
    crc=(crc>>4)^crc4[crc&15];
    return (crc>>4)^crc4[crc&15];
}
static unsigned field16(const uint8_t *p,unsigned start)
{
    unsigned n=start>>3;
    return ((p[n]|p[n+1]<<8|p[n+2]<<16)>>(start&7))&65535;
}
ROM static void mp_finish(phase4_rx_t *r,unsigned mode)
{
    const uint8_t *p=r->frame.bytes;
    unsigned drn=p[3]&15,trellis=(p[3]>>5)&3;
    unsigned mask=(p[4]>>4)|(p[5]<<4)|((p[6]&1)<<12);
    unsigned crc=65535;
    unsigned word=field16(p,18);
    crc=crcbyte(crc,word&255);crc=crcbyte(crc,word>>8);
    word=field16(p,35);crc=crcbyte(crc,word&255);crc=crcbyte(crc,word>>8);
    word=field16(p,52);crc=crcbyte(crc,word&255);crc=crcbyte(crc,word>>8);
    if(p[0]!=255||p[1]!=255||(p[2]&7)!=1||(p[4]&4)||(p[6]&8)||(p[8]&16)
        ||(p[10]&224)||p[11]||((p[4]>>1)&1)!=(mode==P4_MPA)
        ||crc!=field16(p,69)||drn<2||drn>14||trellis==3||!mask)r->failed=mode+1;
    if(!r->failed){
        if(mode==P4_MP){
            r->drn=drn;r->rate_mask=mask;
            for(unsigned i=0;i<3;i++)r->first_frame.words[i]=r->frame.words[i];
            r->mp_frames++;
        }else{
            for(unsigned i=0;i<8;i++)if(p[i]!=(r->first_frame.bytes[i]^(i==4?2:0)))r->failed=mode+1;
            if((p[8]&31)!=(r->first_frame.bytes[8]&31))r->failed=mode+1;
            for(unsigned i=0;i<3;i++)r->first_prime.words[i]=r->frame.words[i];
            r->mpa_frames++;
        }
    }
    r->frame_pos=0;
}
/* Twelve bits per mapping frame, first six differential signs, then six
 * magnitudes. Keep the hash over decoded 12-bit words. */
ROM static void mp_word(phase4_rx_t *r,unsigned mode,unsigned b)
{
    unsigned n=r->frame_pos;
    if(mode==P4_MP)r->mp_crc=(r->mp_crc^b)*16777619u;
    else r->mpa_crc=(r->mpa_crc^b)*16777619u;
    unsigned i=n>>3;
    if(n&4){r->frame.bytes[i]|=(b&15)<<4;r->frame.bytes[i+1]=b>>4;}
    else{r->frame.bytes[i]=b;r->frame.bytes[i+1]=b>>8;}
    r->frame_pos+=12;
    if(r->frame_pos==96){
        unsigned *count=mode==P4_MP?&r->mp_frames:&r->mpa_frames;
        if(!*count)mp_finish(r,mode);
        else{
            const uint32_t *first=mode==P4_MP?r->first_frame.words:r->first_prime.words;
            if(first[0]!=r->frame.words[0]||first[1]!=r->frame.words[1]||first[2]!=r->frame.words[2])r->failed=mode+1;
            else (*count)++;
            r->frame_pos=0;
        }
    }
}
/* Restore nominal centre amplitude from three FILTERED speaker values.
 * 6*y[n]-y[n-1]-y[n+1] cancels both adjacent source symbols:
 * result = (34*x[n]-x[n-2]-x[n+2])/8, before quantization.
 * Thus the two nominal PCM levels remain separated even for worst-case
 * adjacent signs. No source bits or source samples enter the receiver. */
static void observe(phase4_rx_t *r,unsigned mode,int q)
{
    if(mode>=P4_END||r->failed)return;
    unsigned mag=q<0?-q:q, sign=q>=0;
    unsigned n=r->count++;
    if(mode<=P4_BAR){
        /* DIL changes the output scale at this boundary. Skip two
         * contaminated initial Ri observations, not the reversal. */
        if(mode==P4_RI&&n<2){}
        else if(sign!=((r->slot<3)^(mode==P4_BAR))||mag<90||mag>175)r->failed=mode+1;
        else if(mode==P4_RI)r->ri_good++;else r->bar_good++;
        if(++r->slot==6)r->slot=0;
    }else{
        unsigned label=mag<152;
        if(mag<65||mag>242){r->failed=mode+1;return;}
        r->dbits|=(sign^r->sign)<<r->slot;r->mbits|=label<<r->slot;r->sign=sign;
        if(++r->slot==6){
            unsigned b=descramble6(r,r->dbits);
            b|=descramble6(r,r->mbits)<<6;
            if(mode==P4_TRN){
                r->trn_crc=(r->trn_crc^b)*16777619u;
                if(b==4095)r->trn_good+=12;
                else for(unsigned j=0;j<12;j++){if(b&(1u<<j))r->trn_good++;else r->trn_bad++;}
            }else if(mode==P4_ED){
                if(!b)r->ed_good+=12;else r->ed_bad+=12;
            }else mp_word(r,mode,b);
            r->dbits=r->mbits=r->slot=0;
        }
    }
    if(r->count==r->total[mode]){
        if(mode==P4_TRN&&(r->trn_bad||r->slot))r->failed=mode+1;
        if(mode==P4_ED&&(r->ed_bad||r->slot))r->failed=mode+1;
        if(mode>=P4_MP&&(r->frame_pos||r->slot))r->failed=mode+1;
        if(!r->failed)r->mask|=1u<<mode;
        r->count=r->slot=0;
        if(mode==P4_BAR){r->sign=0;r->scrambler=0;}
    }
}
void phase4_push(phase4_rx_t *r,int8_t sample)
{
    if(r->clock>=8192){
        r->clock-=8192;
        if(r->history>=2)observe(r,r->mode2,6*r->y1-r->y2-sample);
        else r->history++;
        r->y2=r->y1;r->y1=sample;
        r->mode2=r->mode1;r->mode1=r->stage;
    }
    r->clock+=8000;
}
