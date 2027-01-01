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
    unsigned high,rate,menu_len;
    uint8_t frame[8],last_menu[8];
    uint32_t shift,valid_bits,bit_count,bit_crc,byte_count,byte_crc;
    unsigned ci,cm,jm,cj,menu_matches,last_ci;
} v21_rx_t;
void v21_rx_init(v21_rx_t *s,unsigned high);
void v21_rx_init_profile(v21_rx_t *s,unsigned high,unsigned rate,unsigned menu_len);
void v21_rx_push(v21_rx_t *s,int8_t sample);
unsigned v21_v32bis_offer(const v21_rx_t *s);
unsigned v21_v90_offer(const v21_rx_t *s,unsigned pcm_role);
typedef struct {
    uint32_t phase,energy,step;
    int32_t i,q;
    unsigned count,consecutive,detected;
} answer_tone_rx_t;
void answer_tone_init(answer_tone_rx_t *s);
void answer_tone_init_rate(answer_tone_rx_t *s,unsigned rate);
void answer_tone_push(answer_tone_rx_t *s,int8_t x);
#endif
