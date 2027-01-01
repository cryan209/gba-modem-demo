#ifndef BAUD_V21_RX_H
#define BAUD_V21_RX_H
#include <stdint.h>
/* Real noncoherent FSK burst receiver. Bit clock acquired from carrier onset,
 * not from the transmitter. Intended for clean internal V.8 monitor signals;
 * a line receiver would require continuous timing recovery and equalization. */
typedef struct {
    uint32_t ph0,ph1,step0,step1,clock,energy;
    int32_t i0,q0,i1,q1;
    unsigned active,silence,run,slot,byte,frame_pos,frame_len;
    unsigned high;
    uint8_t frame[8];
    uint32_t shift,valid_bits,bit_count,bit_crc,byte_count,byte_crc;
    unsigned ci,cm,jm,cj;
} v21_rx_t;
void v21_rx_init(v21_rx_t *s,unsigned high);
void v21_rx_push(v21_rx_t *s,int8_t sample);
#endif
