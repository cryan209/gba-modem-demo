#ifndef GBA_DUPLEX_CALL_H
#define GBA_DUPLEX_CALL_H
#include "modem_tones.h"
#include "v21_rx.h"
#ifdef GBA_NEGOTIATE
#include "info_rx.h"
#include "probe_rx.h"
#include "sync_rx.h"
#include "primary_rx.h"
#include "pcm_train_rx.h"
#include "dil_rx.h"
#include "phase4_rx.h"
#include "data_rx.h"
#include "cp_rx.h"
#include "up_qam_rx.h"
#endif
typedef struct {
    uint32_t start,end;
    unsigned stage;
} call_event_t;
typedef struct {
    modem_tones_t m;
    call_event_t e[30];
    unsigned count,index;
} call_lane_t;
typedef struct {
    call_lane_t caller,answer;
    uint32_t t,end,overlap_samples;
    unsigned stage;
#if !defined(__arm__) || defined(__APPLE__)
    uint32_t source_symbols,source_crc,up_symbols,up_crc,dil_crc;
#endif
    v21_rx_t rx_low,rx_high;
#ifdef GBA_NEGOTIATE
    union {answer_tone_rx_t tone;info_rx_t info[2];phase4_rx_t p4;}; /* V.8, INFO, Phase 4 do not overlap */
    uint32_t v8_end;
    unsigned caller_v8,answer_v8,v8_result,mute;
    unsigned info_mask,info_failed;
    uint32_t info_prefix[4];
    union {probe_rx_t probe;sync_rx_t sync;primary_rx_t primary;pcm_train_rx_t down;}; /* mutually exclusive receive stages */
    probe_result_t probes[4];
    unsigned probe_index,probe_mask,probe_failed;
    unsigned sync_index,sync_mask,sync_failed;
    unsigned primary_mask,primary_failed;
    unsigned pp_good,pp_bad,trn_good,trn_bad;
    uint32_t pp_crc,trn_crc;
    unsigned ja_frames,ja_bad;uint32_t ja_hash;
    unsigned down_index,down_mask,down_failed;
    dil_rx_t dil;
    unsigned p4_index,p4_active;
    union {data_rx_t data;cp_rx_t cp;}; /* CP ends before B1/data */
    unsigned cp_mask,cp_failed;
    uint32_t cp_body[3];
    unsigned data_active,data_mask,data_failed;
    up_qam_rx_t up_qam;
    unsigned up_qam_active;
    uint32_t fast_end;
#endif
} duplex_call_t;
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
#ifdef GBA_AUDIO_DMA
#define UP_QUEUE_N 256u
#else
#define UP_QUEUE_N 32768u
#endif
typedef struct {unsigned write,read,peak;} up_queue_t;
extern up_queue_t up_queue;
unsigned duplex_drain_up(duplex_call_t *s);
#endif
void duplex_reset(duplex_call_t *s);
void duplex_next(duplex_call_t *s,int8_t *left,int8_t *right);
#endif
