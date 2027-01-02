#include "up_bits.h"
#if defined(__arm__) && !defined(__APPLE__)
#define UP_QAM_STORAGE __attribute__((section(".romsymbols")))
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define UP_QAM_STORAGE
#define COLD
#endif
#include "up_bits_tables.h"
COLD void up_bits_init(up_bits_t *r){
    r->hist=UP_GPA_B1;r->z=UP_Z_B1;r->state=UP_TRELLIS_B1;r->epoch=0;
    r->hash=2166136261u;r->bytes=r->frames=r->bad=r->trellis_bad=r->flags=r->recent=0;
    r->pos=r->partial=r->residue=r->work=0;
}
/* Given chronological LSB-first scrambled bits, descramble up to eight
 * at once. The 23-bit register is stored oldest bit first. */
static inline void field(up_bits_t *r,uint32_t x,unsigned n){
    uint32_t mask=(1u<<n)-1;x&=mask;
    unsigned y=(x^r->hist^(r->hist>>18)^(x<<5))&mask;
    r->hist=(r->hist>>n)|(x<<(23-n));
    y=(y<<r->residue)|r->partial;r->residue+=n;
    if(r->residue>=8){
        unsigned b=y&255;r->recent=(r->recent<<8)|b;r->hash=(r->hash^b)*16777619u;r->bytes++;
        r->flags+=(b==0x7e);y>>=8;r->residue-=8;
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
COLD unsigned up_bits_step(up_bits_t *r){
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
