#ifndef BAUD_PCM_TRAIN_RX_H
#define BAUD_PCM_TRAIN_RX_H
#include <stdint.h>
enum { PCM_RX_TRN, PCM_RX_JD, PCM_RX_PRIME, PCM_RX_END };
/* Receiver of sign-coded DS0 training. Local nominal 8000:8192
 * timing; speaker monitor filter has one DS0 group delay. */
typedef struct {
    uint32_t clock,scrambler,trn_crc,jd_crc;
    unsigned mode,previous_mode,first,previous_sign;
    unsigned trn_good,trn_bad,frames,frame_bad,frame_pos,prime_good,prime_bad;
    uint8_t frame[9],first_frame[9];
    unsigned rate_mask,params,frame_crc,frame_valid;
} pcm_train_rx_t;
void pcm_train_init(pcm_train_rx_t *r);
void pcm_train_enter(pcm_train_rx_t *r,unsigned mode);
void pcm_train_push(pcm_train_rx_t *r,int sample);
unsigned pcm_train_partial_ok(const pcm_train_rx_t *r);
/* Native 8k DS0 test entry: no delayed speaker filter. */
void pcm_train_symbol(pcm_train_rx_t *r,unsigned mode,int sample);
#endif
