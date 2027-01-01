#ifndef BAUD_V32_LIVE_H
#define BAUD_V32_LIVE_H
#include "compare_audio.h"
typedef struct {
    uint32_t reg,phase,train_crc,data_crc;
    unsigned role,ev,pos,train_count,data_count,diff,conv,baud;
    int16_t i[9],q[9];
} v32_lane_t;
typedef struct {
    unsigned mode,stage;
    uint32_t t,crc,source_crc,source_count,frac,v8phase[2],source_time;
    int8_t x,y;
    v32_lane_t lane[2];
} v32_live_t;
void v32_live_start(v32_live_t *s,unsigned mode);
void v32_live_next(v32_live_t *s,int8_t *a,int8_t *b);
/* Public, directly testable transmitter symbol and 8kHz sample paths. */
void v32_lane_start(v32_lane_t *s,unsigned role);
unsigned v32_lane_symbol(v32_lane_t *s,int *re,int *im);
int8_t v32_lane_sample(v32_lane_t *s);
#endif
