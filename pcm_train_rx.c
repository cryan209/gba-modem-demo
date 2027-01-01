#include "pcm_train_rx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define COLD
#endif
COLD void pcm_train_init(pcm_train_rx_t *r)
{
    r->clock=8192;r->scrambler=0;r->trn_crc=r->jd_crc=2166136261u;
    r->mode=PCM_RX_TRN;r->previous_mode=PCM_RX_END;r->first=1;r->previous_sign=0;
    r->trn_good=r->trn_bad=r->frames=r->frame_bad=r->frame_pos=r->prime_good=r->prime_bad=0;
    r->rate_mask=r->params=0;r->frame_crc=0xffff;r->frame_valid=1;
    for(unsigned n=0;n<9;n++)r->frame[n]=r->first_frame[n]=0;
}
COLD void pcm_train_enter(pcm_train_rx_t *r,unsigned mode)
{
    r->previous_mode=r->mode;r->mode=mode;r->first=1;r->clock=8192;
}
static unsigned bit(const uint8_t *bits,unsigned pos){return (bits[pos>>3]>>(pos&7))&1u;}
static unsigned crc_step(unsigned crc,unsigned b){return (crc>>1)^(((crc^b)&1)?0x8408:0);}
COLD static void frame_finish(pcm_train_rx_t *r)
{
    if(r->frame_valid&&r->frame_crc==0){
        if(!r->frames){
            unsigned lo=(r->frame[2]>>2)|(r->frame[3]<<6)|(r->frame[4]<<14);
            unsigned hi=(r->frame[4]>>3)|(r->frame[5]<<5);
            r->rate_mask=(lo&0xffff)|((hi&63)<<16);
            r->params=((r->frame[5]>>7)|(r->frame[6]<<1))&15;
            if(!r->rate_mask||!(r->params&12))r->frame_valid=0;
            for(unsigned n=0;n<9;n++)r->first_frame[n]=r->frame[n];
        }
        if(r->frame_valid)r->frames++;else r->frame_bad++;
    }else r->frame_bad++;
    r->frame_pos=0;r->frame_crc=0xffff;r->frame_valid=1;
    for(unsigned n=0;n<9;n++)r->frame[n]=0;
}
COLD unsigned pcm_train_partial_ok(const pcm_train_rx_t *r)
{
    return r->frames&&!r->frame_bad&&r->frame_valid;
}
void pcm_train_symbol(pcm_train_rx_t *r,unsigned mode,int sample)
{
    if(mode==PCM_RX_END)return;
    unsigned sign=sample>=0,erasure=sample>-3&&sample<3;
    unsigned scrambled=mode==PCM_RX_TRN?sign:sign^r->previous_sign;
    unsigned b=(scrambled^(r->scrambler>>22)^(r->scrambler>>17))&1;
    r->scrambler=((r->scrambler<<1)|scrambled)&0x7fffff;r->previous_sign=sign;
    if(mode==PCM_RX_TRN){
        if(b&&!erasure)r->trn_good++;else r->trn_bad++;
        r->trn_crc=(r->trn_crc^b)*16777619u;
    }else if(mode==PCM_RX_JD){
        unsigned n=r->frame_pos;
        if(erasure||(r->frames&&b!=bit(r->first_frame,n)))r->frame_valid=0;
        if(n<17){if(!b)r->frame_valid=0;}
        else if(n==17||n==34||n==51||n>=68||(n>=41&&n<=46)){if(b)r->frame_valid=0;}
        /* Reserved bits 41..46 are also in the CRC information group. */
        if((n>=18&&n<=33)||(n>=35&&n<=50)||(n>=52&&n<=67))r->frame_crc=crc_step(r->frame_crc,b);
        r->frame[n>>3]|=b<<(n&7);r->jd_crc=(r->jd_crc^b)*16777619u;
        if(++r->frame_pos==72)frame_finish(r);
    }else{
        if(!b&&!erasure)r->prime_good++;else r->prime_bad++;
    }
}
void pcm_train_push(pcm_train_rx_t *r,int sample)
{
    if(r->clock>=8192){
        r->clock-=8192;
        pcm_train_symbol(r,r->first?r->previous_mode:r->mode,sample);
        r->first=0;
    }
    r->clock+=8000;
}
