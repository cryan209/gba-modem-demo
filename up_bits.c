#include "up_bits.h"
#if defined(__arm__) && !defined(__APPLE__)
#define UP_QAM_STORAGE __attribute__((section(".romsymbols")))
#define COLD __attribute__((section(".romtext"),noinline))
#define RX_HOT __attribute__((section(".rxhot"),minsize,noinline))
#else
#define UP_QAM_STORAGE
#define COLD
#define RX_HOT
#endif
#include "up_bits_tables.h"
#include "up_hdlc_tables.h"
/* Receive only from the recovered octet stream, with seven undecided
 * bits retained for flags crossing octet boundaries. CRC excludes flags,
 * and only FCS-valid information bytes update the public hash. */
#if defined(__arm__) && !defined(__APPLE__)
uint32_t up_hdlc_log[32] __attribute__((section(".ewram")));
#else
uint32_t up_hdlc_log[32];
#endif
COLD void up_hdlc_init(up_hdlc_t *r){
    r->hash=r->working_hash=2166136261u;r->recent=r->valid_recent=0;
    r->bytes=r->frames=r->bad=r->frame_bytes=r->raw=0;r->crc=65535;
    r->raw_count=r->sync=r->ones=r->bit_count=r->byte=r->tail0=r->tail1=r->aborted=0;
}
static inline void hdlc_consume(up_hdlc_t *r,unsigned x,unsigned n){
    if(!n||!r->sync||r->aborted)return;
    unsigned q=up_unstuff[r->ones][(1u<<n)|(x&((1u<<n)-1))];
    if(q&0x8000){r->aborted=1;return;}
    r->ones=(q>>12)&7;
    n=r->bit_count+((q>>8)&15);
    unsigned b=r->byte|((q&255)<<r->bit_count);
    if(n>=8){
        unsigned v=b&255,c=r->crc;
        r->crc=(c>>8)^up_crc[(c^v)&255];
        if(r->frame_bytes>=2){
            r->working_hash=(r->working_hash^r->tail0)*16777619u;
            r->recent=(r->recent<<8)|r->tail0;
        }
        r->tail0=r->tail1;r->tail1=v;r->frame_bytes++;
        b>>=8;n-=8;
    }
    r->byte=b;r->bit_count=n;
}
RX_HOT static void hdlc_flag(up_hdlc_t *r){
    if(r->sync&&(r->frame_bytes||r->bit_count||r->aborted)){
        if(!r->aborted&&r->frame_bytes>=2&&!r->bit_count&&r->crc==0xf0b8){
            up_hdlc_log[r->frames&31]=r->recent;
            r->frames++;r->bytes+=r->frame_bytes-2;r->hash=r->working_hash;
            r->valid_recent=r->recent;
        }else r->bad++;
    }
    r->ones=r->byte=r->bit_count=r->aborted=0;r->frame_bytes=0;
    r->crc=65535;r->working_hash=r->hash;r->sync=1;r->recent=0;
}
RX_HOT void up_hdlc_byte(up_hdlc_t *r,unsigned b){
    unsigned n=r->raw_count+8,x=r->raw|((b&255)<<r->raw_count);
    unsigned span=n-7;
    unsigned flags=(x>>1)&(x>>2)&(x>>3)&(x>>4)&(x>>5)&(x>>6)&~x&~(x>>7)&((1u<<span)-1);
    if(flags){
        unsigned j=0;while(!(flags&1)){flags>>=1;j++;}
        hdlc_consume(r,x,j);hdlc_flag(r);
        n-=j+8;x>>=j+8;
    }else{hdlc_consume(r,x,span);x>>=span;n=7;}
    r->raw=x;r->raw_count=n;
}

COLD void up_bits_init(up_bits_t *r){
    up_hdlc_init(&r->hdlc);
    r->hist=UP_GPA_B1;r->z=UP_Z_B1;r->state=UP_TRELLIS_B1;r->epoch=0;
    r->hash=2166136261u;r->bytes=r->frames=r->bad=r->trellis_bad=r->flags=r->recent=0;
    r->pos=r->partial=r->residue=r->work=0;
}
/* Given chronological LSB-first scrambled bits, descramble up to eight
 * at once. The 23-bit register is stored oldest bit first. */
RX_HOT static void field(up_bits_t *r,uint32_t x,unsigned n){
    uint32_t mask=(1u<<n)-1;x&=mask;
    unsigned y=(x^r->hist^(r->hist>>18)^(x<<5))&mask;
    r->hist=(r->hist>>n)|(x<<(23-n));
    y=(y<<r->residue)|r->partial;r->residue+=n;
    if(r->residue>=8){
        unsigned b=y&255;r->recent=(r->recent<<8)|b;r->hash=(r->hash^b)*16777619u;r->bytes++;
        r->flags+=(b==0x7e);up_hdlc_byte(&r->hdlc,b);y>>=8;r->residue-=8;
    }
    r->partial=y;
}
static inline unsigned pair_rank(unsigned a,unsigned b){return a<9-b?a:9-b;}
static inline unsigned rank4(unsigned a,unsigned b,unsigned c,unsigned d){
    unsigned x=a+b,y=c+d;
    return up_pref2[x*19+y]+pair_rank(c,d)*up_g2[x]+pair_rank(a,b);
}
/* No non-linear encoder or precoding on this negotiated fixture.
 * Validate hard trellis branches, then invert shell and differential
 * mapping. This is not a soft Viterbi decoder. */
RX_HOT static unsigned up_bits_step_impl(up_bits_t *r){
    unsigned k=r->work;
    if(!k)return 0;
    if(k<=4){
        unsigned i=k-1,a=r->points[2*i],b=r->points[2*i+1];
        if(a==65535||b==65535){r->bad++;r->work=0;return 1;}
        unsigned za=(a>>9)&3,zb=(b>>9)&3;
        unsigned v0=(i==0&&(r->epoch&7)==0)?(0x5feeu>>(r->epoch>>3))&1:0;
        unsigned u0=(r->state&1)^v0;
        if(((za^zb)&1)!=u0){r->trellis_bad++;r->work=0;return 1;}
        unsigned ib=(((za-r->z)&3)<<1)|(((zb-za-u0)&3)>>1);
        r->iq[i]=ib|((a&31)<<3)|((b&31)<<8);
        r->z=za;r->state=up_trellis[r->state*16+up_label[(a>>11)*8+(b>>11)]];
    }else if(k==5){
        unsigned m[8];for(unsigned i=0;i<8;i++)m[i]=(r->points[i]&511)>>5;
        unsigned wa=m[0]+m[1]+m[2]+m[3],wb=m[4]+m[5]+m[6]+m[7];
        r->shell=up_z8[wa+wb]+up_pref4[wa*37+wb]+rank4(m[4],m[5],m[6],m[7])*up_g4[wa]+rank4(m[0],m[1],m[2],m[3]);
        if(r->shell>=(1u<<26)){r->bad++;r->work=0;return 1;}
        field(r,r->shell,8);field(r,r->shell>>8,8);
    }else if(k==6){
        field(r,r->shell>>16,8);field(r,r->shell>>24,2);
    }else{
        unsigned v=r->iq[k-7];
        field(r,v,8);field(r,v>>8,5);
        if(k==10){
            r->frames++;if(++r->epoch==112)r->epoch=0;r->work=0;return 1;
        }
    }
    r->work++;return 1;
}
#if defined(__arm__) && !defined(__APPLE__)
extern const uint32_t __up_rx_code_start[];
unsigned (*up_bits_active)(up_bits_t *)=up_bits_step_impl;
COLD void up_bits_cache(const uint32_t *p){
    up_bits_active=p?(unsigned (*)(up_bits_t *))((uintptr_t)p+(uintptr_t)up_bits_step_impl-(uintptr_t)__up_rx_code_start):up_bits_step_impl;
}
COLD unsigned up_bits_step(up_bits_t *r){return up_bits_active(r);}
#else
unsigned up_bits_step(up_bits_t *r){return up_bits_step_impl(r);}
#endif
COLD void up_bits_symbol(up_bits_t *r,unsigned i,unsigned q){
    if(r->bad||r->trellis_bad)return;
    r->points[r->pos++]=up_inverse[i*40+q];
    if(r->pos==8){
        r->pos=0;r->work=1;
#if !defined(__arm__) || defined(__APPLE__)
        while(up_bits_step(r)){}
#endif
    }
}

#if defined(__arm__) && !defined(__APPLE__)
/* Consume a complete set of hard decisions in one bounded work unit.
 * The FIFO contains only demodulated indices, never transmitter bits. */
COLD void up_bits_frame(up_bits_t *r,const uint16_t *codes){
    unsigned bad=0;
    for(unsigned i=0;i<8;i++){
        unsigned code=codes[i];
        if(code==65535){bad++;continue;}
        r->points[i]=up_inverse[(code>>6)*40+(code&63)];
    }
    r->bad+=bad;
    if(!r->bad&&!r->trellis_bad)r->work=1;
}
#endif
