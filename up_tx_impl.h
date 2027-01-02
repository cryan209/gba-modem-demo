/* Bounded, live V.34 upstream mapping for the negotiated 31.2k/3200
 * clean-line mode, 16-state trellis, no non-linear map or precoder.
 * Input is arbitrary chronological packed bits. Each preparation slice
 * has a bounded amount of work; the ring supplies complete frames ahead of consumption. */
#ifndef BAUD_UP_TX_IMPL_H
#define BAUD_UP_TX_IMPL_H
#include "up_tx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define UP_QAM_STORAGE __attribute__((section(".romsymbols")))
#define UP_TX_STORAGE UP_QAM_STORAGE
#define TX_COLD __attribute__((section(".romtext"),noinline))
#ifdef GBA_NEGOTIATE
#define TX_HOT __attribute__((section(".txhot"),noinline))
#else
#define TX_HOT __attribute__((noinline))
#endif
#else
#define UP_QAM_STORAGE
#define UP_TX_STORAGE
#define TX_COLD
#define TX_HOT
#endif
#include "up_bits_tables.h"
#include "up_tx_tables.h"
#undef UP_TX_STORAGE
#undef UP_QAM_STORAGE
static TX_COLD void up_tx_reset(up_tx_t *t){
    t->hist=UP_GPA_B1;t->z=UP_Z_B1;t->state=UP_TRELLIS_B1;t->epoch=0;
    t->bitpos=0;t->work=0;t->prepared=t->consumed=t->missed=0;
}
/* Exact reciprocal quotient; n < 670*d. Q19 underestimates by <1,
 * so one correction is enough. No software divide on ARM7. */
static inline unsigned tx_div(unsigned n,unsigned d,unsigned recip){
    unsigned q=(n*recip)>>19;
    return q+((n-q*d)>=d);
}
static inline unsigned tx_field(up_tx_t *t,const uint8_t *source,unsigned bytes,unsigned n){
    unsigned k=t->bitpos>>3,off=t->bitpos&7,x=0;
    if(k+2<bytes)x=source[k]|(source[k+1]<<8)|(source[k+2]<<16);
    else for(unsigned i=0;i<3;i++){
        unsigned b=k+i<bytes?source[k+i]:0x7e;
        x|=b<<(8*i);
    }
    x=(x>>off)&((1u<<n)-1);
    unsigned y=x^t->hist^(t->hist>>18);
    y^=y<<5;y^=y<<10;y&=(1u<<n)-1;
    t->hist=(t->hist>>n)|(y<<(23-n));
    t->bitpos+=n;
    return y;
}
static inline unsigned tx_point(unsigned index,unsigned rot,uint16_t *p){
    unsigned i=index*4+rot;*p=(uint16_t)i;return tx_label[i];
}
static TX_COLD unsigned up_tx_tick(up_tx_t *t,const uint8_t *source,unsigned bytes){
    unsigned work=t->work;
    if(!work){if(t->prepared>=t->consumed+UP_TX_RING)return 0;work=1;}
    if(work==1){
        unsigned low=tx_field(t,source,bytes,13);
        t->rank=low|(tx_field(t,source,bytes,13)<<13);
    }else if(work==2){
        unsigned lo=0,hi=72;
        while(hi-lo>1){unsigned mid=(hi+lo)>>1;if(up_z8[mid]<=t->rank)lo=mid;else hi=mid;}
        t->a=lo;t->rank-=up_z8[lo];
    }else if(work==3){
        unsigned a=t->a,lo=a>36?a-36:0,hi=(a<36?a:36)+1;
        while(hi-lo>1){unsigned mid=(lo+hi)>>1;if(up_pref4[mid*37+a-mid]<=t->rank)lo=mid;else hi=mid;}
        t->b=lo;t->rank-=up_pref4[lo*37+a-lo];
    }else if(work==4){
        unsigned b=t->b,a=t->a-b,d=up_g4[b],r=t->rank;
        unsigned q=tx_div(r,d,tx_recip[b]);
        t->quartet[0]=tx_quartet[tx_quartet_off[b]+r-q*d];
        t->quartet[1]=tx_quartet[tx_quartet_off[a]+q];
    }else{
        unsigned pair=work-5,ring=t->quartet[pair>>1]>>((pair&1)*8);
        unsigned field=tx_field(t,source,bytes,13),za=(t->z+((field>>1)&3))&3;
        unsigned v0=pair==0&&(t->epoch&7)==0?(0x5feeu>>(t->epoch>>3))&1:0;
        unsigned zb=(za+((field&1)<<1)+((t->state&1)^v0))&3;
        unsigned a=tx_point(((ring&15)<<5)|((field>>3)&31),za,&t->iq[t->prepared&(UP_TX_RING-1)][2*pair]);
        unsigned b=tx_point((((ring>>4)&15)<<5)|(field>>8),zb,&t->iq[t->prepared&(UP_TX_RING-1)][2*pair+1]);
        t->z=za;t->state=up_trellis[t->state*16+up_label[a*8+b]];
        if(pair==3){t->prepared++;if(++t->epoch==112)t->epoch=0;t->work=0;return 1;}
    }
    t->work=work+1;return 1;
}
static TX_HOT void up_tx_symbol(up_tx_t *t,unsigned index,int16_t *re,int16_t *im){
    unsigned pos=index&7;
    unsigned frame=index>>3;
    if(frame>=t->prepared){t->missed++;*re=*im=0;if(pos==7)t->consumed=frame+1;return;}
    uint32_t iq=tx_iq[t->iq[frame&(UP_TX_RING-1)][pos]];*re=(int16_t)iq;*im=(int16_t)(iq>>16);
    if(pos==7)t->consumed=frame+1;
}
#endif
