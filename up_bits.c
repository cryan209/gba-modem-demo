#include "up_bits.h"
#if defined(__arm__) && !defined(__APPLE__)
#define UP_QAM_STORAGE __attribute__((section(".romsymbols")))
#define UP_INVERSE_LINKAGE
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
static inline __attribute__((always_inline)) void hdlc_consume_q(up_hdlc_t *r,unsigned q){
    if(q&0x8000){r->aborted=1;return;}
    r->ones=(q>>12)&7;
    unsigned n=r->bit_count+((q>>8)&15);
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
RX_HOT static void hdlc_consume(up_hdlc_t *r,unsigned x,unsigned n){
    if(!n||!r->sync||r->aborted)return;
    hdlc_consume_q(r,up_unstuff[r->ones][(1u<<n)|(x&((1u<<n)-1))]);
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
    unsigned flags=up_hdlc_flag_mask(x,span);
    if(flags){
        unsigned j=0;while(!(flags&1)){flags>>=1;j++;}
        hdlc_consume(r,x,j);hdlc_flag(r);
        n-=j+8;x>>=j+8;
    }else{
        if(r->sync&&!r->aborted){
            if(span==8)hdlc_consume_q(r,up_unstuff[r->ones][256|(x&255)]);
            else hdlc_consume(r,x,span);
        }
        x>>=span;n=7;
    }
    r->raw=x;r->raw_count=n;
}

COLD void up_bits_init(up_bits_t *r){
    up_hdlc_init(&r->hdlc);
    r->hist=UP_GPA_B1;r->z=UP_Z_B1;r->state=UP_TRELLIS_B1;r->epoch=0;
    r->hash=2166136261u;r->bytes=r->frames=r->bad=r->trellis_bad=r->flags=r->recent=0;
    r->pos=r->partial=r->residue=r->work=0;
}
/* Given chronological LSB-first scrambled bits, descramble up to twenty-three
 * at once. The 23-bit register is stored oldest bit first. */
RX_HOT static void field(up_bits_t *r,uint32_t x,unsigned n){
    unsigned y=up_gpa_field(&r->hist,x,n);
    unsigned bits=r->residue+n;
    y=(y<<r->residue)|r->partial;
    if(bits>=8){
        uint32_t hash=r->hash,recent=r->recent,flags=r->flags,bytes=r->bytes;
        do{
            unsigned b=y&255;recent=(recent<<8)|b;hash=(hash^b)*16777619u;bytes++;
            flags+=(b==0x7e);up_hdlc_byte(&r->hdlc,b);y>>=8;bits-=8;
        }while(bits>=8);
        r->hash=hash;r->recent=recent;r->flags=flags;r->bytes=bytes;
    }
    r->residue=bits;r->partial=y;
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
    if(k==1){
        unsigned z=r->z,state=r->state;
        unsigned v0=(r->epoch&7)==0?(0x5feeu>>(r->epoch>>3))&1:0;
        for(unsigned i=0;i<4;i++){
            unsigned a=r->points[2*i],b=r->points[2*i+1];
            if(a==65535||b==65535){r->bad++;r->z=z;r->state=state;r->work=0;return 1;}
            unsigned za=(a>>9)&3,zb=(b>>9)&3;
            unsigned u0=(state&1)^v0;v0=0;
            if(((za^zb)&1)!=u0){r->trellis_bad++;r->z=z;r->state=state;r->work=0;return 1;}
            unsigned ib=(((za-z)&3)<<1)|(((zb-za-u0)&3)>>1);
            r->iq[i]=ib|((a&31)<<3)|((b&31)<<8);
            z=za;state=up_trellis[state*16+up_label[(a>>11)*8+(b>>11)]];
        }
        r->z=z;r->state=state;r->work=5;return 1;
    }else if(k==5){
        unsigned m[8];for(unsigned i=0;i<8;i++)m[i]=(r->points[i]&511)>>5;
        unsigned wa=m[0]+m[1]+m[2]+m[3],wb=m[4]+m[5]+m[6]+m[7];
        r->shell=up_z8[wa+wb]+up_pref4[wa*37+wb]+rank4(m[4],m[5],m[6],m[7])*up_g4[wa]+rank4(m[0],m[1],m[2],m[3]);
        if(r->shell>=(1u<<26)){r->bad++;r->work=0;return 1;}
        field(r,r->shell,23);
    }else if(k==6){
        field(r,(r->shell>>23)|((uint32_t)r->iq[0]<<3)|((uint32_t)r->iq[1]<<16),23);
    }else if(k==7){
        field(r,(r->iq[1]>>7)|((uint32_t)r->iq[2]<<6)|((uint32_t)r->iq[3]<<19),23);
    }else{
        field(r,r->iq[3]>>4,9);
        r->frames++;if(++r->epoch==112)r->epoch=0;r->work=0;return 1;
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
    /* The slicer has already looked up the inverse constellation point. */
    if(r->bad||r->trellis_bad)return;
    _Static_assert(__builtin_offsetof(up_bits_t,points)%4==0,"aligned frame");
    typedef uint32_t alias_word __attribute__((may_alias));
    alias_word *dst=(alias_word*)r->points;
    const alias_word *src=(const alias_word*)codes;
    __asm__ volatile("ldmia %[src], {r4-r7}\n"
                     "stmia %[dst], {r4-r7}"
                     : : [src] "r"(src), [dst] "r"(dst)
                     : "r4","r5","r6","r7","memory");
    r->work=1;
}
COLD void up_bits_point(up_bits_t *r,unsigned code){
    if(r->bad||r->trellis_bad)return;
    r->points[r->pos++]=(uint16_t)code;
    if(r->pos==8){r->pos=0;r->work=1;}
}
#endif
