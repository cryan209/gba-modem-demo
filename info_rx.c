#include "info_rx.h"
extern const int16_t sine256[256];
#if defined(__arm__) && !defined(__APPLE__)
#define ROM __attribute__((section(".romtext"),noinline))
#else
#define ROM
#endif
ROM void info_rx_init(info_rx_t *r,unsigned rate,unsigned hz,unsigned length,unsigned offset)
{
    if((rate!=8000 && rate!=8192)||(hz!=1200 && hz!=2400)||length<32||length>112||offset>=rate){
        r->valid=0;r->rate=0;return;
    }
    r->phase=0;
    /* Supported receive clocks: 8192 or 8000 Hz. */
    r->step=rate==8192 ? hz<<19 : (hz==1200 ? 644245094u : 1288490189u);
    r->clock=offset;r->rate=rate;r->target=length-16;
    r->i=r->q=r->prev_i=r->prev_q=0;
    r->count=r->valid=r->prev_valid=r->bad=r->sync=0;
    r->crc=0xffff;
    for(unsigned n=0;n<sizeof r->body;n++)r->body[n]=0;
}
void info_rx_push(info_rx_t *r,int sample)
{
    if(r->valid||!r->rate)return;
    unsigned p=r->phase>>24;
    r->phase+=r->step;
    r->i+=sample*(sine256[(p+64)&255]>>8);
    r->q+=sample*(sine256[p]>>8);
    r->clock+=600;
    if(r->clock<r->rate)return;
    r->clock-=r->rate;
    int i=r->i>>5,q=r->q>>5;
    r->i=r->q=0;
    int energy=i*i+q*q;
    if(energy<50*50){
        r->prev_valid=0;r->sync=0;r->count=0;return;
    }
    unsigned bit=(i*r->prev_i+q*r->prev_q)<0;
    unsigned prev=r->prev_valid;
    r->prev_i=i;r->prev_q=q;r->prev_valid=1;
    if(!prev)return;
    if(!r->count){
        r->sync=(r->sync<<1)|bit;
        if((r->sync&0x3ff)==0x372){
            r->count=1;r->crc=0xffff;
            for(unsigned n=0;n<sizeof r->body;n++)r->body[n]=0;
        }
        return;
    }
    unsigned n=r->count-1;
    if(n<r->target){
        r->body[n>>3]|=bit<<(n&7);
        r->crc=(r->crc>>1)^(((r->crc^bit)&1)?0x8408:0);
    }else if(!bit){
        r->bad++;r->count=0;r->sync=0;return;
    }
    if(++r->count==r->target+5){
        if(!r->crc)r->valid=1;else r->bad++;
        r->count=0;r->sync=0;
    }
}
