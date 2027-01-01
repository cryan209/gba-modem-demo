#ifndef BAUD_DATA_RX_H
#define BAUD_DATA_RX_H
#include <stdint.h>
typedef struct {
    unsigned clock,slot,sign,dbits;
    uint8_t labels[7],pending[7];
    unsigned pending_pos,mode,failed,b1_good,b1_bad,symbols,data_symbols;
    int previous;
    uint32_t scrambler,bit_hash,byte_hash,working_hash;
    unsigned raw,raw_count,sync,ones,byte,bit_count,crc,frame_bytes,tail0,tail1;
    unsigned flags,frames,bad_frames,bytes,stuffed,decoded_bits;
    uint32_t recent,valid_recent;
} data_rx_t;
#ifdef GBA_NEGOTIATE
extern uint32_t gba_payload_log[64];
#endif
void data_rx_init(data_rx_t *r);
void data_rx_enter(data_rx_t *r);
void data_rx_push(data_rx_t *r,int sample);
void data_rx_flush(data_rx_t *r);
void data_rx_tick(data_rx_t *r);
#endif
