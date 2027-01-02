#ifndef BAUD_UP_BITS_H
#define BAUD_UP_BITS_H
#include <stdint.h>
typedef struct {
    uint32_t hash,working_hash,recent,valid_recent;
    uint16_t bytes,frames,bad,frame_bytes,crc,raw;
    uint8_t raw_count,sync,ones,bit_count,byte,tail0,tail1,aborted;
} up_hdlc_t;
extern uint32_t up_hdlc_log[32];
void up_hdlc_init(up_hdlc_t *r);
void up_hdlc_byte(up_hdlc_t *r,unsigned b);
typedef struct {
    up_hdlc_t hdlc;
    uint32_t hist,hash,recent,bytes,frames,bad,trellis_bad,flags;
    uint16_t points[8];
    uint32_t shell;
    uint16_t iq[4];
    uint8_t pos,z,state,epoch,partial,residue,work;
} up_bits_t;
/* Chronological LSB-first field, 1..23 bits; self-synchronizing GPA. */
static inline uint32_t up_gpa_field(uint32_t *hist,uint32_t x,unsigned n){
    uint32_t mask=(1u<<n)-1,h=*hist;x&=mask;
    uint32_t y=(x^h^(h>>18)^(x<<5))&mask;
    *hist=(h>>n)|(x<<(23-n));
    return y;
}
/* Find all complete HDLC flags in up to fifteen chronological bits.
 * Three run-erosion steps replace six separate shifted operands. */
static inline unsigned up_hdlc_flag_mask(unsigned x,unsigned span){
    unsigned ones=x&(x>>1);ones&=ones>>2;ones&=ones>>2;
    return (ones>>1)&~x&~(x>>7)&((1u<<span)-1);
}
void up_bits_init(up_bits_t *r);
unsigned up_bits_step(up_bits_t *r);
#if defined(__arm__) && !defined(__APPLE__)
extern unsigned (*up_bits_active)(up_bits_t *);
void up_bits_cache(const uint32_t *p);
void up_bits_frame(up_bits_t *r,const uint16_t *codes);
void up_bits_point(up_bits_t *r,unsigned code);
#endif
void up_bits_symbol(up_bits_t *r,unsigned i,unsigned q);
#endif
