#ifndef BAUD_PHASE4_RX_H
#define BAUD_PHASE4_RX_H
#include <stdint.h>
enum { P4_RI, P4_BAR, P4_TRN, P4_MP, P4_MPA, P4_ED, P4_END };
typedef struct {
    unsigned clock,stage,mode1,mode2,history;
    int y1,y2;
    unsigned mask,failed,ri_good,bar_good,trn_good,trn_bad;
    unsigned total[6],count,slot,sign,dbits,mbits,frame_pos;
    unsigned ed_good,ed_bad,mp_frames,mpa_frames,drn,rate_mask,mp_crc,mpa_crc;
    uint32_t scrambler,trn_crc;
    union {uint8_t bytes[12];uint32_t words[3];} frame,first_frame,first_prime;
} phase4_rx_t;
void phase4_init(phase4_rx_t *r,const unsigned total[6]);
void phase4_enter(phase4_rx_t *r);
void phase4_push(phase4_rx_t *r,int8_t sample);
#endif
