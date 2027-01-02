#include "v21_rx.h"
#define RATE 8192u
#define BAUD 300u
#define FNV UINT32_C(16777619)
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
#define V21_COLD __attribute__((section(".romtext"),noinline))
#else
#define V21_COLD
#endif
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
#define V21_TABLE __attribute__((section(".ewram_init")))
#else
#define V21_TABLE
#endif
static const int8_t sin64[64] V21_TABLE={0,12,25,37,49,60,71,81,90,98,106,112,117,122,125,126,127,126,125,122,117,112,106,98,90,81,71,60,49,37,25,12,0,-12,-25,-37,-49,-60,-71,-81,-90,-98,-106,-112,-117,-122,-125,-126,-127,-126,-125,-122,-117,-112,-106,-98,-90,-81,-71,-60,-49,-37,-25,-12};
static void reset_burst(v21_rx_t *s)
{
    s->ph0=s->ph1=s->clock=s->energy=0;
    s->i0=s->q0=s->i1=s->q1=0;
    s->active=s->silence=s->run=s->slot=s->byte=0;
    s->frame_pos=s->frame_len=0;s->shift=s->valid_bits=0;
}
#define STEP8(hz) ((uint32_t)(((uint64_t)(hz)*4294967296ULL+4000)/8000))
#if defined(GBA_V32_LIVE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
V21_COLD void v21_rx_init_profile(v21_rx_t *s,unsigned high,unsigned rate,unsigned menu_len)
{
    reset_burst(s);s->high=high;
    s->rate=rate==8000?8000:8192;s->menu_len=menu_len==6?6:8;
    s->step0=s->rate==8000?(high?STEP8(1850):STEP8(1180)):((high?1850u:1180u)<<19);
    s->step1=s->rate==8000?(high?STEP8(1650):STEP8(980)):((high?1650u:980u)<<19);
    s->bit_count=s->byte_count=0;s->bit_crc=s->byte_crc=UINT32_C(2166136261);
    s->ci=s->cm=s->jm=s->cj=s->menu_matches=s->last_ci=0;
}
#if defined(GBA_V32_LIVE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
V21_COLD void v21_rx_init(v21_rx_t *s,unsigned high){v21_rx_init_profile(s,high,8192,8);}
V21_COLD static void accept_byte(v21_rx_t *s,unsigned byte)
{
    if(s->frame_pos==0){
        /* V.8 CI has two bytes; CM/JM uses the configured six- or eight-byte profile.
         * Sync determines frame type. Payload is recovered, not compared
         * against the transmit fixture or populated from expected values. */
        s->frame_len=byte==0xe0?s->menu_len:(!s->high&&byte==0?2:0);
        if(!s->frame_len){s->slot=0;return;}
    }
    s->frame[s->frame_pos++]=(uint8_t)byte;
    if(s->frame_pos==s->frame_len){
        for(unsigned i=0;i<s->frame_len;i++){
            s->byte_crc=(s->byte_crc^s->frame[i])*FNV;s->byte_count++;
        }
        if(s->frame_len==2){s->ci++;s->last_ci=s->frame[1];}
        else {
            unsigned match=s->menu_matches!=0;
            for(unsigned i=0;i<s->menu_len;i++){
                if(match&&s->last_menu[i]!=s->frame[i])match=0;
                s->last_menu[i]=s->frame[i];
            }
            s->menu_matches=match?s->menu_matches+1:1;
            if(s->high)s->jm++;else s->cm++;
        }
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
    if((s->clock+=BAUD)<s->rate)return;
    s->clock-=s->rate;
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

/* Validate this demo's eight-octet V-series data menu. V.8 modulation
 * octet tag 5 has V.90 at bit 5, V.34 at bit 6; PCM availability tag 7
 * has analogue (1) or digital (2) in the top three bits. Require two
 * identical decoded menus and the opposite PCM role. This is not a
 * generic variable-length V.8 menu capability parser. */
#if defined(GBA_V32_LIVE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
V21_COLD unsigned v21_v90_offer(const v21_rx_t *s,unsigned pcm_role)
{
    const uint8_t *m=s->last_menu;
    return s->menu_len==8 && s->menu_matches>=2 && m[0]==0xe0 && m[1]==0xc1 &&
           (m[2]&0x7f)==0x65 && (m[6]&0x1f)==7 &&
           ((m[6]>>5)&pcm_role)!=0;
}

/* Validate the recovered six-byte V.32bis/V.22bis demo offer.
 * Not a generic variable length V.8 parser. */
V21_COLD unsigned v21_v32bis_offer(const v21_rx_t *s){
    const uint8_t *m=s->last_menu;
    return s->menu_len==6&&s->menu_matches>=2&&m[0]==0xe0&&m[1]==0xc1&&
        m[2]==0x05&&m[3]==0x13&&m[4]==0x10&&m[5]==0x2a;
}
/* Narrowband 2100 Hz answer-tone detector. Eight consecutive 64-sample
 * coherent energy windows assert carrier; no transmit-state input.
 * This detects the tone, not the ANSam modulation/reversal semantics. */
#if defined(GBA_V32_LIVE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
V21_COLD void answer_tone_init_rate(answer_tone_rx_t *s,unsigned rate)
{
    s->step=rate==8000?STEP8(2100):2100u<<19;
    s->phase=s->energy=s->count=s->consecutive=s->detected=0;
    s->i=s->q=0;
}
#if defined(GBA_V32_LIVE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
V21_COLD void answer_tone_init(answer_tone_rx_t *s){answer_tone_init_rate(s,8192);}
void answer_tone_push(answer_tone_rx_t *s,int8_t x)
{
    if(s->detected)return;
    unsigned a=s->phase>>26;
    s->phase+=s->step;
    s->i+=x*sin64[(a+16)&63];s->q+=x*sin64[a];s->energy+=x*x;
    if(++s->count==64){
        int i=s->i>>7,q=s->q>>7;
        unsigned p=(unsigned)(i*i+q*q);
        if(s->energy>1024&&p>17*s->energy){
            if(++s->consecutive>=8)s->detected=1;
        }else s->consecutive=0;
        s->count=s->energy=0;s->i=s->q=0;
    }
}
