#ifndef BAUD_V32_QAM_RX_H
#define BAUD_V32_QAM_RX_H
#include <stdint.h>
enum { QAM_IDLE, QAM_TRAIN, QAM_DATA, QAM_FAIL };
typedef struct {
    int32_t real,imag;
    uint32_t energy;
    unsigned diff,conv;
} v32_qam_fit_t;
typedef struct {
    int8_t pcm[54];
    unsigned pos,age,slot,symbol,role,state,best;
    uint32_t best_score,best_energy,pending_gain,bias;
    uint32_t timing_error[3],timing_count[3];
    int32_t gain_i,gain_q;
    uint32_t scrambler;
    v32_qam_fit_t fit[4];
    int32_t inverse_i,inverse_q;
    unsigned diff,conv,b1_good,errors;
    unsigned byte,nbits,bytes,crc,last_byte;
    unsigned event,until_trace,trace_count;
    uint8_t trace[6];
} v32_qam_rx_t;
void v32_qam_rx_init(v32_qam_rx_t *s,unsigned role,unsigned slot,uint32_t scrambler);
void v32_qam_rx_push(v32_qam_rx_t *s,int8_t sample);
#endif
