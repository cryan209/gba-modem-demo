#ifndef BAUD_SYNC_RX_H
#define BAUD_SYNC_RX_H
#include <stdint.h>
/* Phase-continuous two-tone correlation of known local S/Sbar receive
 * windows. Analogue primary carrier plus upper alternating-symbol sideband;
 * digital Sd fundamental plus 4 kHz odd harmonic. Signed 8-bit PCM.
 * Requires at least 128 S samples and 24 Sbar samples. */
typedef struct {
    uint32_t phase[2],step[2];
    int32_t i[2],q[2],ref_i[2],ref_q[2];
    unsigned cut,end,t,digital,s,bar,ref_energy;
} sync_rx_t;
void sync_rx_init(sync_rx_t *r,unsigned digital,unsigned s_samples,unsigned bar_samples);
void sync_rx_push(sync_rx_t *r,int sample);
#endif
