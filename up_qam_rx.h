#ifndef BAUD_UP_QAM_RX_H
#define BAUD_UP_QAM_RX_H
#include <stdint.h>
#include "up_bits.h"
typedef struct {
#if !defined(__arm__) || defined(__APPLE__)
    int16_t pcm[38];
    uint32_t t,data_q;
    unsigned pos;
#endif
    up_bits_t bits;
#if defined(__arm__) && !defined(__APPLE__)
    uint32_t dec_read,dec_write,dec_peak;
#endif
    /* Host: time in 1/25-sample units. ARM: sample index <<5 | phase. */
    uint32_t next_q,symbol,hash,recent;
    int16_t data_gain[7][2];
    int32_t fit_i,fit_q,energy,gain_i,gain_q,inv_i,inv_q;
    unsigned rot,b1_good,b1_bad,good,bad,failed,silent;
} up_qam_rx_t;
void up_qam_init(up_qam_rx_t *r);
void up_qam_data(up_qam_rx_t *r);
void up_qam_push(up_qam_rx_t *r,int sample);
extern const uint32_t up_qam_fir[25][19];
#if defined(__arm__) && !defined(__APPLE__)
void up_qam_cache(const uint32_t *p);
unsigned up_qam_drain_decision(up_qam_rx_t *r);
void up_qam_observe(up_qam_rx_t *r,const int16_t *newest,unsigned frac);
#endif
#endif
