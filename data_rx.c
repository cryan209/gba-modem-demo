#include "data_rx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#define ROM_DATA __attribute__((section(".romsymbols")))
#else
#define COLD
#define ROM_DATA
#endif
#ifdef GBA_NEGOTIATE
extern const uint8_t baud_reverse6[64];
#define rev baud_reverse6
#else
static const uint8_t rev[64]={0,32,16,48,8,40,24,56,4,36,20,52,12,44,28,60,2,34,18,50,10,42,26,58,6,38,22,54,14,46,30,62,1,33,17,49,9,41,25,57,5,37,21,53,13,45,29,61,3,35,19,51,11,43,27,59,7,39,23,55,15,47,31,63};
#endif
COLD void data_rx_init(data_rx_t *r)
{
    r->clock=8192;r->slot=r->sign=r->dbits=0;r->pending_pos=7;
    r->mode=r->failed=r->b1_good=r->b1_bad=r->symbols=r->data_symbols=0;
    r->previous=0;r->scrambler=0;
    r->bit_hash=r->byte_hash=r->working_hash=2166136261u;
    r->raw=r->raw_count=r->sync=r->ones=r->byte=r->bit_count=r->frame_bytes=r->tail0=r->tail1=0;
    r->flags=r->frames=r->bad_frames=r->bytes=r->stuffed=r->decoded_bits=0;r->crc=65535;
}
COLD void data_rx_enter(data_rx_t *r)
{
    r->mode=1;r->clock=8192;
}
static unsigned descramble(data_rx_t *r,unsigned b)
{
    unsigned old=r->scrambler;
    r->scrambler=((old<<6)|rev[b])&0x7fffff;
    return b^rev[((old>>17)^(old>>12))&63];
}
/* Invert the known 1/8 one-symbol echo using only the previously
 * recovered level. A signed 16-bit line is distinct from speaker PCM. */
static int slice(data_rx_t *r,int sample)
{
    int x=sample-(r->previous>>3);
    unsigned a=(x<0?-x:x)+132;
    unsigned c=a>=4096?5:a>=2048?4:a>=1024?3:a>=512?2:1;
    int m=((int)(a>>c)-132+4)>>3;
    if(m<0||m>15)return -1;
    unsigned u=(c<<4)|(unsigned)m;
    if(u<25||u>88)return -1;
    int v=((m*8+132)<<c)-132;
    if(x<0)v=-v;
    int error=x-v;
    if(error< -7||error>7)return -1;
    r->previous=v;
    r->dbits|=((x>=0)^r->sign)<<r->slot;r->sign=x>=0;
    return 88-u;
}
static const uint16_t crc4[16]={0,0x1081,0x2102,0x3183,0x4204,0x5285,0x6306,0x7387,0x8408,0x9489,0xa50a,0xb58b,0xc60c,0xd68d,0xe70e,0xf78f};
static void octet(data_rx_t *r,unsigned b)
{
    unsigned c=r->crc^b;c=(c>>4)^crc4[c&15];r->crc=(c>>4)^crc4[c&15];
    if(r->frame_bytes>=2)r->working_hash=(r->working_hash^r->tail0)*16777619u;
    r->tail0=r->tail1;r->tail1=b;r->frame_bytes++;
}
#include "hdlc_rx_tables.h"
static void consume(data_rx_t *r,unsigned x,unsigned n)
{
    if(!n||!r->sync)return;
    unsigned q=unstuff[r->ones][(1u<<n)|(x&((1u<<n)-1))];
    if(q&0x8000){r->failed=3;return;}
    r->ones=(q>>9)&7;r->stuffed+=(q>>12)&3;
    n=r->bit_count+((q>>6)&7);
    unsigned byte=r->byte|((q&63)<<r->bit_count);
    if(n>=8){octet(r,byte&255);byte>>=8;n-=8;}
    r->byte=byte;r->bit_count=n;
}
COLD static void flag(data_rx_t *r)
{
    if(r->sync&&(r->frame_bytes||r->bit_count)){
        if(r->frame_bytes>=2&&!r->bit_count&&r->crc==0xf0b8){
            r->frames++;r->bytes+=r->frame_bytes-2;r->byte_hash=r->working_hash;
        }else{r->bad_frames++;r->failed=3;}
    }
    r->flags++;r->ones=r->byte=r->bit_count=r->frame_bytes=0;
    r->crc=65535;r->working_hash=r->byte_hash;r->sync=1;
}
/* The queue stores up to seven undecided bits, LSB-first. Test all
 * possible eight-bit flags in the combined 13-bit word in parallel.
 * Only the prefix before a flag can contain payload. No per-bit loop. */
static void hdlc_group(data_rx_t *r,unsigned b)
{
    unsigned n=r->raw_count+6,x=r->raw|(b<<r->raw_count);
    r->decoded_bits+=6;
    if(n>=8){
        unsigned span=n-7;
        unsigned j=flag_at[x];
        if(j&&j<=span){
            j--;
            consume(r,x,j);if(!r->failed)flag(r);
            n-=j+8;x>>=j+8;
        }else{
            consume(r,x,span);x>>=span;n=7;
        }
    }
    r->raw=x;r->raw_count=n;
}
/* Spread the 42 decoded bits across later DS0 samples. The previous
 * six-symbol frame is drained before the next one completes. */
static void drain(data_rx_t *r)
{
    if(r->pending_pos==7)return;
    if(r->failed){r->pending_pos=7;return;}
    unsigned b=r->pending[r->pending_pos++];
    r->bit_hash=(r->bit_hash^b)*16777619u;
    hdlc_group(r,b);
}
COLD void data_rx_flush(data_rx_t *r){while(r->pending_pos<7)drain(r);}
void data_rx_tick(data_rx_t *r){drain(r);if(r->pending_pos==6)drain(r);}
#if defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
__attribute__((minsize))
#endif
void data_rx_push(data_rx_t *r,int sample)
{
    if(r->failed)return;
    if(r->clock>=8192){
        r->clock-=8192;
        if(r->mode){drain(r);if(r->slot==5)drain(r);}
        int u=slice(r,sample);
        if(u<0){r->failed=r->mode?2:1;return;}
        r->labels[r->slot]=(uint8_t)u;
        if(r->mode)r->data_symbols++;else r->symbols++;
        if(++r->slot==6){
            unsigned b=descramble(r,r->dbits);
            if(!r->mode){
                if(b==63)r->b1_good+=6;else r->b1_bad+=6;
                for(unsigned k=0;k<6;k++){
                    if(descramble(r,r->labels[k])==63)r->b1_good+=6;else r->b1_bad+=6;
                }
                if(r->b1_bad)r->failed=1;
            }else{
                r->pending[0]=b;
                for(unsigned k=0;k<6;k++)r->pending[k+1]=descramble(r,r->labels[k]);
                r->pending_pos=0;
            }
            r->slot=r->dbits=0;
        }
    }
    r->clock+=8000;
}
