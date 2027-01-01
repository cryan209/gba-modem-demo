#ifndef GBA_INFO_RX_H
#define GBA_INFO_RX_H
#include <stdint.h>
/* Nominal-rate 600-baud differential BPSK receiver. No shared TX state.
 * Reset near the receive window; sample timing offset is in 600/RATE ticks.
 * Input is signed 8-bit PCM. Clock 8000 or 8192 Hz, carrier 1200/2400 Hz.
 * Length 49/62/70/109 includes 12 fill/sync bits, payload, 16 CRC bits
 * and 4 fill bits. Body stores received payload and CRC LSB-first. */
typedef struct {
    uint32_t phase,step,clock,rate;
    int32_t i,q,prev_i,prev_q;
    uint16_t sync,crc;
    unsigned target,count,valid,prev_valid,bad;
    uint8_t body[12];
} info_rx_t;
void info_rx_init(info_rx_t *r,unsigned rate,unsigned hz,unsigned length,unsigned offset);
void info_rx_push(info_rx_t *r,int sample);
#endif
