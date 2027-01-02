#ifndef BAUD_DATA_RX_H
#define BAUD_DATA_RX_H
#include <stdint.h>
typedef struct {
    unsigned clock,slot,sign,dbits;
    uint8_t labels[7],pending[7];
    unsigned pending_pos,mode,failed,b1_good,b1_bad,symbols,data_symbols;
    int previous;
    uint32_t scrambler,bit_hash,byte_hash,working_hash;
    unsigned raw,raw_count,sync,ones,byte,bit_count,crc,frame_bytes,tail0,tail1;
    unsigned flags,frames,bad_frames,bytes,stuffed,decoded_bits;
    uint32_t recent,valid_recent;
} data_rx_t;
#ifdef GBA_NEGOTIATE
extern uint32_t gba_payload_log[64];
#endif
/* Invert the GPC over a complete seven-label/42-bit mapping frame. */
static inline void data_rx_descramble(uint32_t *state,const uint8_t labels[7],uint8_t pending[7]){
    /* Each label contains six chronological scrambled bits.
     * The first 24 bits include feedback from the new word at
     * delays 18 and 23; the final 18 need only the prior state. */
    uint32_t a=labels[0]|(labels[1]<<6)|(labels[2]<<12)|(labels[3]<<18);
    uint32_t b=labels[4]|(labels[5]<<6)|(labels[6]<<12);
    uint32_t h=*state;
    uint32_t x=a^h^(h>>5)^(a<<18)^(a<<23);
    h=a>>1;
    uint32_t y=b^h^(h>>5);
    *state=(h>>18)|(b<<5);
    pending[0]=x&63;pending[1]=(x>>6)&63;
    pending[2]=(x>>12)&63;pending[3]=(x>>18)&63;
    pending[4]=y&63;pending[5]=(y>>6)&63;pending[6]=(y>>12)&63;
}
void data_rx_init(data_rx_t *r);
void data_rx_enter(data_rx_t *r);
void data_rx_push(data_rx_t *r,int sample);
void data_rx_flush(data_rx_t *r);
void data_rx_tick(data_rx_t *r);
#endif
