#ifndef BAUD_PRIMARY_RX_H
#define BAUD_PRIMARY_RX_H
#include <stdint.h>
/* Nominal V.34 primary 3200-baud/1828.57 Hz receiver, using an
 * independent local receive clock. PP trains phase/gain; TRN decisions
 * supply the GPa descrambler. No TX symbol or oscillator state. */
typedef struct {
    int8_t pcm[66];
    uint32_t phase,t,next_q,symbol,scrambler,pp_crc,trn_crc;
    int32_t gain_i,gain_q,fit_i,fit_q;
    unsigned pos,mode,pattern,pp_good,pp_bad,trn_good,trn_bad,lock;
#ifdef GBA_NEGOTIATE
    uint32_t ja_q,ja_hash,ja_first_hash;
    unsigned last_k,ja_pos,ja_crc,ja_frames,ja_bad,ja_trn_target;uint32_t ja_head[2];
#endif
} primary_rx_t;
void primary_rx_init(primary_rx_t *r);
void primary_rx_trn(primary_rx_t *r);
#ifdef GBA_NEGOTIATE
void primary_rx_ja(primary_rx_t *r);
#endif
void primary_rx_push(primary_rx_t *r,int sample);
#endif
