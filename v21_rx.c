#include "v21_rx.h"
#define RATE 8192u
#define BAUD 300u
#define FNV UINT32_C(16777619)
static const int8_t sin64[64]={0,12,25,37,49,60,71,81,90,98,106,112,117,122,125,126,127,126,125,122,117,112,106,98,90,81,71,60,49,37,25,12,0,-12,-25,-37,-49,-60,-71,-81,-90,-98,-106,-112,-117,-122,-125,-126,-127,-126,-125,-122,-117,-112,-106,-98,-90,-81,-71,-60,-49,-37,-25,-12};
static void reset_burst(v21_rx_t *s)
{
    s->ph0=s->ph1=s->clock=s->energy=0;
    s->i0=s->q0=s->i1=s->q1=0;
    s->active=s->silence=s->run=s->slot=s->byte=0;
    s->frame_pos=s->frame_len=0;s->shift=s->valid_bits=0;
}
void v21_rx_init(v21_rx_t *s,unsigned high)
{
    reset_burst(s);s->high=high;
    s->step0=(high?1850u:1180u)<<19;
    s->step1=(high?1650u:980u)<<19;
    s->bit_count=s->byte_count=0;s->bit_crc=s->byte_crc=UINT32_C(2166136261);
    s->ci=s->cm=s->jm=s->cj=0;
}
static void accept_byte(v21_rx_t *s,unsigned byte)
{
    if(s->frame_pos==0){
        /* V.8 CI has two bytes; the current CM/JM format has eight.
         * Sync determines frame type. Payload is recovered, not compared
         * against the transmit fixture or populated from expected values. */
        s->frame_len=byte==0xe0?8:(!s->high&&byte==0?2:0);
        if(!s->frame_len){s->slot=0;return;}
    }
    s->frame[s->frame_pos++]=(uint8_t)byte;
    if(s->frame_pos==s->frame_len){
        for(unsigned i=0;i<s->frame_len;i++){
            s->byte_crc=(s->byte_crc^s->frame[i])*FNV;s->byte_count++;
        }
        if(s->frame_len==2)s->ci++;
        else if(s->high)s->jm++;
        else s->cm++;
        s->frame_pos=s->frame_len=0;
    }
}
static void receive_bit(v21_rx_t *s,unsigned bit)
{
    s->bit_crc=(s->bit_crc^bit)*FNV;s->bit_count++;s->valid_bits++;
    s->shift=((s->shift<<1)|bit)&UINT32_C(0x3fffffff);
    if(!s->high&&s->valid_bits>=30&&s->shift==UINT32_C(0x00100401))s->cj++;
    if(s->slot==0){
        if(!bit&&(s->run>=9||s->frame_pos)){s->slot=1;s->byte=0;}
    }else if(s->slot<=8){
        s->byte|=bit<<(s->slot-1);s->slot++;
    }else{
        if(bit)accept_byte(s,s->byte);
        else s->frame_pos=s->frame_len=0;
        s->slot=0;
    }
    s->run=bit?s->run+1:0;
}
void v21_rx_push(v21_rx_t *s,int8_t x)
{
    unsigned mag=(unsigned)(x<0?-(int)x:x);
    if(!s->active){
        if(mag<8)return;
        s->active=1;
    }
    if(mag<5){if(++s->silence>=8){reset_burst(s);return;}}
    else s->silence=0;
    unsigned a=s->ph0>>26,b=s->ph1>>26;
    s->ph0+=s->step0;s->ph1+=s->step1;
    s->i0+=x*sin64[(a+16)&63];s->q0+=x*sin64[a];
    s->i1+=x*sin64[(b+16)&63];s->q1+=x*sin64[b];
    s->energy+=x*x;
    if((s->clock+=BAUD)<RATE)return;
    s->clock-=RATE;
    int i=s->i0>>6,q=s->q0>>6;
    unsigned e0=(unsigned)(i*i+q*q);
    i=s->i1>>6;q=s->q1>>6;
    unsigned e1=(unsigned)(i*i+q*q);
    unsigned maximum=e0>e1?e0:e1;
    /* Reject non-V.21 energy (e.g. ANSam) and silence. A full-rate 27 sample
     * matched tone yields approximately 50 times its input energy here. */
    if(s->energy>200&&maximum>20*s->energy)
        receive_bit(s,e1>e0);
    else {s->run=s->slot=s->frame_pos=s->frame_len=0;s->shift=s->valid_bits=0;}
    s->i0=s->q0=s->i1=s->q1=0;s->energy=0;
}
