#ifndef BAUD_CP_RX_H
#define BAUD_CP_RX_H
#include <stdint.h>
/* Independent nominal 3200-baud QPSK receiver, single-constellation
 * 292-bit V.90 Table 14 frames. Carrier phase cancels differentially;
 * the sample clock starts at the local receive window, not TX state. */
typedef struct {
    int8_t pcm[66];
    uint32_t phase,t,next_q,scrambler,hash,first_hash;
    int32_t last_i,last_q;
    unsigned pos,ones,bit_pos,start_bit,crc,bad,frames,rejected;
    uint32_t header,first_header;
    unsigned rate_mask,first_rate_mask;
} cp_rx_t;
void cp_rx_init(cp_rx_t *r);
void cp_rx_push(cp_rx_t *r,int sample);
#endif
