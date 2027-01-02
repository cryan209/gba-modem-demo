#include "up_qam_rx.h"
#if defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#pragma clang section rodata=".romsymbols"
#endif
#include "protocol_fixture.h"
#if defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#pragma clang section rodata=""
#endif
#include "up_qam_tables.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
extern const uint16_t up_inverse[1600];
static const uint32_t (*active_fir)[19]=up_qam_fir;
/* Demodulate actual line PCM first; the hard mapper and HDLC parser
 * consume only recovered inverse constellation points in a separate queue. */
#ifndef UP_DECISION_N
#ifdef GBA_AUDIO_DMA
#define UP_DECISION_N 1024u
#else
#define UP_DECISION_N 8192u
#endif
#endif
static uint16_t decision_fifo[UP_DECISION_N] __attribute__((section(".ewram"),aligned(4)));
#ifdef GBA_AUDIO_DMA
static inline void queue_decision
#else
COLD static void queue_decision
#endif
(up_qam_rx_t *r,unsigned code){
    unsigned w=r->dec_write,lag=w-r->dec_read;
    if(lag>=UP_DECISION_N){r->failed=3;return;}
    decision_fifo[w&(UP_DECISION_N-1)]=(uint16_t)code;r->dec_write=w+1;
}
__attribute__((noinline)) unsigned up_qam_drain_decision(up_qam_rx_t *r){
    if(r->bits.work)return up_bits_active(&r->bits);
    unsigned available=r->dec_write-r->dec_read;
    if(!available)return 0;
    if(available>=8&&!(r->dec_read&7)&&!r->bits.pos){
        up_bits_frame(&r->bits,&decision_fifo[r->dec_read&(UP_DECISION_N-1)]);
        r->dec_read+=8;return 1;
    }
    unsigned code=decision_fifo[r->dec_read++&(UP_DECISION_N-1)];
    if(code==65535)r->bits.bad++;
    else up_bits_point(&r->bits,code);
    return 1;
}
COLD void up_qam_cache(const uint32_t *p){active_fir=(const uint32_t (*)[19])p;}
#else
#define COLD
#define active_fir up_qam_fir
#endif
#define B1_N 128u
#define DELAY_Q 865u
COLD void up_qam_init(up_qam_rx_t *r){
    up_bits_init(&r->bits);
    r->symbol=r->rot=0;
#if defined(__arm__) && !defined(__APPLE__)
    /* Packed integer sample index and fractional phase, 35/10 for B1. */
    r->next_q=(35u<<5)|10u;r->dec_read=r->dec_write=r->dec_peak=0;
#else
    r->next_q=DELAY_Q;
#endif
#if !defined(__arm__) || defined(__APPLE__)
    r->t=r->data_q=r->pos=0;
    for(unsigned i=0;i<38;i++)r->pcm[i]=0;
#endif
    r->fit_i=r->fit_q=r->energy=r->gain_i=r->gain_q=r->inv_i=r->inv_q=0;
    r->b1_good=r->b1_bad=r->good=r->bad=r->failed=r->silent=r->recent=0;r->hash=2166136261u;
}
#if !defined(__arm__) || defined(__APPLE__)
COLD void up_qam_data(up_qam_rx_t *r){r->data_q=r->t*25+DELAY_Q;}
#endif
/* Independent bounded fixed-point complex sum. Low 22 bits contain
 * signed Q; subtracting it yields I. Sample is in the short multiplier. */
static inline int64_t up_filter(const int16_t *x,const uint32_t *f){
#if defined(__arm__) && !defined(__APPLE__)
    uint32_t lo=0,hi=0;unsigned groups=3,v;
    __asm__ volatile(
      "1:\n"
      ".rept 2\n"
      "ldmia %[f]!,{r4-r6}\n"
      "ldrsh %[v],[%[x]],#-2\n"
      "smlal %[lo],%[hi],r4,%[v]\n"
      "ldrsh %[v],[%[x]],#-2\n"
      "smlal %[lo],%[hi],r5,%[v]\n"
      "ldrsh %[v],[%[x]],#-2\n"
      "smlal %[lo],%[hi],r6,%[v]\n"
      ".endr\n"
      "subs %[groups],%[groups],#1\n"
      "bne 1b\n"
      "ldr r4,[%[f]]\n"
      "ldrsh %[v],[%[x]]\n"
      "smlal %[lo],%[hi],r4,%[v]"
      : [f] "+&r"(f),[x] "+&r"(x),[lo] "+&r"(lo),[hi] "+&r"(hi),[groups] "+&r"(groups),[v] "=&r"(v)
      : : "r4","r5","r6","cc","memory");
    return (int64_t)(((uint64_t)hi<<32)|lo);
#else
    int64_t a=0;for(unsigned k=0;k<19;k++)a+=(int64_t)x[k]*(int32_t)f[k];return a;
#endif
}
COLD static int32_t divide(int32_t num,uint32_t den){
    if(!den)return 0;
    unsigned neg=num<0,n=neg?(unsigned)-num:(unsigned)num,q=0;
    n+=den/2;unsigned d=den,bit=1;
    while(d<=n/2){d<<=1;bit<<=1;}
    do{if(n>=d){n-=d;q|=bit;}d>>=1;bit>>=1;}while(bit);
    return neg?-(int32_t)q:(int32_t)q;
}
COLD static void fit(up_qam_rx_t *r,unsigned n,int i,int q){
    if(n>=20&&n<88){
        int a=UP_B1_IQ[n][0]>>5,b=UP_B1_IQ[n][1]>>5;
        i>>=5;q>>=5;
        r->fit_i+=i*a+q*b;r->fit_q+=q*a-i*b;r->energy+=a*a+b*b;
    }else if(n==88)r->gain_i=divide((r->fit_i>>8)*4096,(unsigned)r->energy>>8);
    else if(n==89)r->gain_q=divide((r->fit_q>>8)*4096,(unsigned)r->energy>>8);
    else if(n==90||n==91){
        unsigned den=(r->gain_i*r->gain_i+r->gain_q*r->gain_q)>>8;
        if(den<4096){r->failed=1;return;}
        if(n==90)r->inv_i=divide(r->gain_i*65536,den);
        else r->inv_q=divide(-r->gain_q*65536,den);
    }
}
static const int16_t axis[20] UP_QAM_STORAGE={596,1789,2982,4175,5368,6561,7754,8947,10140,11333,12526,13719,14912,16105,17298,18491,19684,20876,22069,23262};
static int slice(int v,int *valid,unsigned *index){
    unsigned mag=v<0?-v:v,k=(mag*55u)>>16;
    if(k>=20){*valid=0;k=19;}
    int level=axis[k],err=(int)mag-level;
    if(err< -596||err>596)*valid=0;
    *index=v<0?19-k:20+k;
    return v<0?-level:level;
}
COLD static void up_train_symbol(up_qam_rx_t *r,unsigned n,unsigned rot,int i,int q){
    if(n<92){
        int c=up_qam_rot[0][rot][0],s=up_qam_rot[0][rot][1];
        fit(r,n,(i*c+q*s)>>14,(q*c-i*s)>>14);
        return;
    }
    if(n>=118){
        /* Compose the nominal rotations with measured gain off the
         * data hot path. The final B1 pulse tails are not qualified. */
        if(n<125){
            unsigned k=n-118;int c=up_qam_rot[1][k][0],s=up_qam_rot[1][k][1];
            r->data_gain[k][0]=(r->inv_i*c+r->inv_q*s+8192)>>14;
            r->data_gain[k][1]=(r->inv_q*c-r->inv_i*s+8192)>>14;
        }
        return;
    }
    int c=up_qam_rot[0][rot][0],s=up_qam_rot[0][rot][1];
    int x=(i*c+q*s)>>14,y=(q*c-i*s)>>14;
    int a=(x*r->inv_i-y*r->inv_q+2048)>>12,b=(y*r->inv_i+x*r->inv_q+2048)>>12;
    unsigned ix,iy;int valid=1,re=slice(a,&valid,&ix),im=slice(b,&valid,&iy);
    if(valid&&re==UP_B1_IQ[n][0]&&im==UP_B1_IQ[n][1])r->b1_good++;else r->b1_bad++;
}
static inline void up_symbol(up_qam_rx_t *r,int i,int q){
    unsigned n=r->symbol++,rot=r->rot;
    if(++r->rot==7)r->rot=0;
    if(n<128){up_train_symbol(r,n,rot,i,q);return;}
    int c=r->data_gain[rot][0],s=r->data_gain[rot][1];
    int a=(i*c-q*s+2048)>>12,b=(i*s+q*c+2048)>>12;
    unsigned ix,iy;int valid=1,re=slice(a,&valid,&ix),im=slice(b,&valid,&iy);
    if(a>-300&&a<300&&b>-300&&b<300){if(++r->silent>=8)r->failed=2;}else r->silent=0;
#if defined(__arm__) && !defined(__APPLE__)
    unsigned code=65535;
    if(valid){r->good++;code=up_inverse[ix*40+iy];}
    else r->bad++;
    queue_decision(r,code);
#else
    if(valid){r->good++;up_bits_symbol(&r->bits,ix,iy);}
    else {r->bad++;r->bits.bad++;}
#endif
    r->hash=(r->hash^(uint16_t)re)*16777619u;r->hash=(r->hash^(uint16_t)im)*16777619u;
    r->recent=(uint16_t)re|((uint32_t)(uint16_t)im<<16);
}
#if defined(__arm__) && !defined(__APPLE__)
void up_qam_observe(up_qam_rx_t *r,const int16_t *newest,unsigned frac){
    int64_t v=up_filter(newest,active_fir[frac]);
    int32_t q=(int32_t)((uint32_t)v<<10)>>10;
    int32_t i=(int32_t)(((uint32_t)v>>22)|((uint32_t)(v>>32)<<10))+(q<0);
    up_symbol(r,i>>4,q>>4);
}
#else
void up_qam_push(up_qam_rx_t *r,int sample){
    if(sample< -16384||sample>=16384){r->failed=1;return;}
    if(!r->pos)r->pos=19;
    --r->pos;r->pcm[r->pos]=r->pcm[r->pos+19]=(int16_t)(sample>>4);
    unsigned n=r->t++*25;
    if(r->data_q&&r->symbol==B1_N){r->next_q=r->data_q;r->data_q=0;r->rot=0;}
    if(n<r->next_q)return;
    unsigned frac=n-r->next_q;r->next_q+=64;
    int64_t v=up_filter(r->pcm+r->pos,active_fir[frac]);
    int32_t q=(int32_t)((uint32_t)v<<10)>>10;
    int32_t i=(int32_t)(((uint32_t)v>>22)|((uint32_t)(v>>32)<<10))+(q<0);
    i>>=4;q>>=4;
    up_symbol(r,i,q);
}

#endif
