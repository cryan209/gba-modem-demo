#ifndef BAUD_DIL_RX_H
#define BAUD_DIL_RX_H
#include <stdint.h>
/* Measurement descriptor: zero reference, known sign/training patterns,
 * locally scheduled timing. Every received sample narrows an admissible
 * magnitude range; low levels can be indistinguishable after 8-bit output. */
typedef struct {
    unsigned clock,segment,pos,lo,hi,symbols,good,bad,exact,ambiguous;
    uint32_t range_crc;
} dil_rx_t;
void dil_rx_init(dil_rx_t *r);
void dil_rx_push(dil_rx_t *r,int8_t sample);
#endif
