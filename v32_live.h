#ifndef BAUD_V32_LIVE_H
#define BAUD_V32_LIVE_H
#include "compare_audio.h"
#include "v21_rx.h"
#include "v32_rate_rx.h"
#include "v32_qam_rx.h"
enum { V32_AUTO, V32_HOLD, V32_LOOP_CI, V32_LOOP_ANS, V32_LOOP_MENU,
       V32_LOOP_CJ, V32_LOOP_AC, V32_LOOP_S, V32_LOOP_SBAR, V32_LOOP_TRN,
       V32_LOOP_R, V32_LOOP_E, V32_LOOP_B1, V32_LOOP_DATA, V32_MODES };
enum { TRACE_CI, TRACE_CM, TRACE_JM, TRACE_CJ, TRACE_DTE, TRACE_QAM,
       TRACE_ANS, TRACE_AC, TRACE_A, TRACE_S, TRACE_TSYM, TRACE_R, TRACE_E, TRACE_B1, TRACE_LOSS, TRACE_RESTART };
enum { TRACE_TX, TRACE_RX, TRACE_DET };
#define V32_TRACE_CAP 256u
typedef struct {
    uint32_t stamp;
    union { struct {uint8_t lane,dir,kind,n;}; uint32_t meta;};
    union {uint8_t bytes[8];uint32_t packed[2];};
} v32_trace_event_t;
typedef struct {
    unsigned ordinal,phase,slot,byte;
    uint8_t payload[6];
} v32_tx_trace_t;
typedef struct {
    uint32_t reg,phase,train_crc,data_crc;
    unsigned role,ev,pos,train_count,data_count,diff,conv,baud;
    unsigned stream,pattern,prbs,acq_gate,acquired,sync_seen,test;
    unsigned trace_ready,trace_kind,train_trace_ready,control_ready,control_kind,control_word;
    uint8_t trace_dte[6],trace_qam[8],trace_train[8];
    int16_t i[9],q[9];
} v32_lane_t;
typedef struct {
    uint32_t phase0,phase1,phase2,energy;
    int32_t i0,q0,i1,q1,i2,q2;
    unsigned count,consecutive,detected,alternating;
} v32_acq_rx_t;
typedef struct {
    unsigned mode,stage;
    uint32_t t,crc,source_crc,source_count,frac,v8phase[2],source_time;
    int8_t x,y;
    v32_lane_t lane[2];
    v21_rx_t rx_low,rx_high;
    answer_tone_rx_t tone;
    v32_acq_rx_t ac[2],sync[2];
    v32_rate_rx_t rate_rx[2];
    v32_qam_rx_t qam_rx[2];
    uint32_t ci_end,ans_start,ans_end,cm_start,cm_end,cj_end,jm_start,jm_end,training_start[2];
    unsigned v8_result,acq_result,sync_result,rate_result,mute;
    uint32_t lab_start,lab_retry_at;
    unsigned lab_reset_step,lab_retries;
    v32_tx_trace_t tx_trace[2];
    #if defined(__arm__) && !defined(__APPLE__)
    v32_trace_event_t *trace;
#else
    v32_trace_event_t trace[V32_TRACE_CAP];
#endif
    unsigned trace_head,trace_count,trace_total;
    uint32_t trace_crc;
} v32_live_t;
void v32_live_start(v32_live_t *s,unsigned mode);
void v32_live_next(v32_live_t *s,int8_t *a,int8_t *b);
/* On-screen states describe actual transmitter state, never received carrier. */
enum { V32_IDLE, V32_DIAL, V32_CI, V32_MENU, V32_CJ, V32_AC,
       V32_SYNC, V32_TRN, V32_RATE, V32_B1, V32_DATA, V32_PHASES };
enum { V32_PRBS, V32_ALT, V32_FLAGS };
unsigned v32_live_phase(const v32_live_t *s,unsigned role);
void v32_acq_init(v32_acq_rx_t *s,unsigned alternating);
void v32_acq_push(v32_acq_rx_t *s,int8_t sample);
const v32_trace_event_t *v32_trace_get(const v32_live_t *s,unsigned index);
void v32_live_set_pattern(v32_live_t *s,unsigned pattern);
/* Public, directly testable transmitter symbol and 8kHz sample paths. */
void v32_lane_start(v32_lane_t *s,unsigned role);
unsigned v32_lane_symbol(v32_lane_t *s,int *re,int *im);
int8_t v32_lane_sample(v32_lane_t *s);
#endif
