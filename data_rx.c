#include "data_rx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#define ROM_DATA __attribute__((section(".ewram_init")))
#else
#define COLD
#define ROM_DATA
#endif
#ifdef GBA_NEGOTIATE
#if defined(__arm__) && !defined(__APPLE__)
uint32_t gba_payload_log[64] __attribute__((section(".ewram")));
#else
uint32_t gba_payload_log[64];
#endif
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
    r->recent=r->valid_recent=0;
    r->flags=r->frames=r->bad_frames=r->bytes=r->stuffed=r->decoded_bits=0;r->crc=65535;
}
COLD void data_rx_enter(data_rx_t *r)
{
    r->mode=1;r->clock=8192;
}
/* Invert the known 1/8 one-symbol echo using only the previously
 * recovered level. A signed 16-bit line is distinct from speaker PCM. */
#include "data_slice_tables.h"
static int slice(data_rx_t *r,int sample)
{
    int x=sample-(r->previous>>3);
    unsigned mag=x<0?-x:x;
    if(mag>=sizeof slice_lut/sizeof *slice_lut)return -1;
    unsigned q=slice_lut[mag];if(!q)return -1;
    int v=(int)(q>>6);if(x<0)v=-v;
    r->previous=v;
    r->dbits|=((x>=0)^r->sign)<<r->slot;r->sign=x>=0;
    return q&63;
}
/* Reflected HDLC CRC-16, one table access per octet. */
const uint16_t gba_crc8[256] ROM_DATA __attribute__((aligned(4)))={
    0x0000,0x1189,0x2312,0x329b,0x4624,0x57ad,0x6536,0x74bf,0x8c48,0x9dc1,0xaf5a,0xbed3,0xca6c,0xdbe5,0xe97e,0xf8f7,
    0x1081,0x0108,0x3393,0x221a,0x56a5,0x472c,0x75b7,0x643e,0x9cc9,0x8d40,0xbfdb,0xae52,0xdaed,0xcb64,0xf9ff,0xe876,
    0x2102,0x308b,0x0210,0x1399,0x6726,0x76af,0x4434,0x55bd,0xad4a,0xbcc3,0x8e58,0x9fd1,0xeb6e,0xfae7,0xc87c,0xd9f5,
    0x3183,0x200a,0x1291,0x0318,0x77a7,0x662e,0x54b5,0x453c,0xbdcb,0xac42,0x9ed9,0x8f50,0xfbef,0xea66,0xd8fd,0xc974,
    0x4204,0x538d,0x6116,0x709f,0x0420,0x15a9,0x2732,0x36bb,0xce4c,0xdfc5,0xed5e,0xfcd7,0x8868,0x99e1,0xab7a,0xbaf3,
    0x5285,0x430c,0x7197,0x601e,0x14a1,0x0528,0x37b3,0x263a,0xdecd,0xcf44,0xfddf,0xec56,0x98e9,0x8960,0xbbfb,0xaa72,
    0x6306,0x728f,0x4014,0x519d,0x2522,0x34ab,0x0630,0x17b9,0xef4e,0xfec7,0xcc5c,0xddd5,0xa96a,0xb8e3,0x8a78,0x9bf1,
    0x7387,0x620e,0x5095,0x411c,0x35a3,0x242a,0x16b1,0x0738,0xffcf,0xee46,0xdcdd,0xcd54,0xb9eb,0xa862,0x9af9,0x8b70,
    0x8408,0x9581,0xa71a,0xb693,0xc22c,0xd3a5,0xe13e,0xf0b7,0x0840,0x19c9,0x2b52,0x3adb,0x4e64,0x5fed,0x6d76,0x7cff,
    0x9489,0x8500,0xb79b,0xa612,0xd2ad,0xc324,0xf1bf,0xe036,0x18c1,0x0948,0x3bd3,0x2a5a,0x5ee5,0x4f6c,0x7df7,0x6c7e,
    0xa50a,0xb483,0x8618,0x9791,0xe32e,0xf2a7,0xc03c,0xd1b5,0x2942,0x38cb,0x0a50,0x1bd9,0x6f66,0x7eef,0x4c74,0x5dfd,
    0xb58b,0xa402,0x9699,0x8710,0xf3af,0xe226,0xd0bd,0xc134,0x39c3,0x284a,0x1ad1,0x0b58,0x7fe7,0x6e6e,0x5cf5,0x4d7c,
    0xc60c,0xd785,0xe51e,0xf497,0x8028,0x91a1,0xa33a,0xb2b3,0x4a44,0x5bcd,0x6956,0x78df,0x0c60,0x1de9,0x2f72,0x3efb,
    0xd68d,0xc704,0xf59f,0xe416,0x90a9,0x8120,0xb3bb,0xa232,0x5ac5,0x4b4c,0x79d7,0x685e,0x1ce1,0x0d68,0x3ff3,0x2e7a,
    0xe70e,0xf687,0xc41c,0xd595,0xa12a,0xb0a3,0x8238,0x93b1,0x6b46,0x7acf,0x4854,0x59dd,0x2d62,0x3ceb,0x0e70,0x1ff9,
    0xf78f,0xe606,0xd49d,0xc514,0xb1ab,0xa022,0x92b9,0x8330,0x7bc7,0x6a4e,0x58d5,0x495c,0x3de3,0x2c6a,0x1ef1,0x0f78,
};
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
static const uint16_t *active_crc8=gba_crc8;
#else
#define active_crc8 gba_crc8
#endif
static void octet(data_rx_t *r,unsigned b)
{
    unsigned c=r->crc;r->crc=(c>>8)^active_crc8[(c^b)&255];
    if(r->frame_bytes>=2){r->working_hash=(r->working_hash^r->tail0)*16777619u; r->recent=(r->recent<<8)|r->tail0;}
    r->tail0=r->tail1;r->tail1=b;r->frame_bytes++;
}
#include "hdlc_rx_tables.h"
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
static const uint16_t (*active_unstuff)[128]=gba_unstuff;
COLD void data_overlay_tables(const uint16_t *crc,const uint16_t *unstuff){active_crc8=crc;active_unstuff=(const uint16_t (*)[128])unstuff;}
#else
#define active_unstuff gba_unstuff
#endif
static void consume(data_rx_t *r,unsigned x,unsigned n)
{
    if(!n||!r->sync)return;
    unsigned q=active_unstuff[r->ones][(1u<<n)|(x&((1u<<n)-1))];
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
            #ifdef GBA_NEGOTIATE
            gba_payload_log[r->frames&63]=r->recent;
#endif
            r->frames++;r->bytes+=r->frame_bytes-2;r->byte_hash=r->working_hash;r->valid_recent=r->recent;
        }else{r->bad_frames++;r->failed=3;}
    }
    r->flags++;r->ones=r->byte=r->bit_count=r->frame_bytes=0;
    r->crc=65535;r->working_hash=r->byte_hash;r->sync=1;r->recent=0;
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
void data_rx_push(data_rx_t *r,int sample)
{
    if(r->failed)return;
    if(r->clock>=8192){
        r->clock-=8192;
        if(r->mode){drain(r);if(r->slot==5)drain(r);}
        int u=slice(r,sample);
        if(u<0){r->failed=r->mode?2:1;return;}
        r->labels[r->slot+1]=(uint8_t)u;
        if(r->mode)r->data_symbols++;else r->symbols++;
        if(++r->slot==6){
            r->labels[0]=(uint8_t)r->dbits;
            unsigned reg=r->scrambler;
            for(unsigned k=0;k<7;k++){
                unsigned b=r->labels[k];
                r->pending[k]=b^rev[((reg>>17)^(reg>>12))&63];
                reg=((reg<<6)|rev[b])&0x7fffff;
            }
            r->scrambler=reg;
            if(!r->mode){
                for(unsigned k=0;k<7;k++){
                    if(r->pending[k]==63)r->b1_good+=6;else r->b1_bad+=6;
                }
                if(r->b1_bad)r->failed=1;
            }else r->pending_pos=0;
            r->slot=r->dbits=0;
        }
    }
    r->clock+=8000;
}
