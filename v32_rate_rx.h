#ifndef BAUD_V32_RATE_RX_H
#define BAUD_V32_RATE_RX_H
#include <stdint.h>
enum { V32_RATE_NONE,V32_RATE_R,V32_RATE_E };
typedef struct {
    int32_t i,q;
    uint32_t scrambler,shift,bits,r_end;
    unsigned previous,r_word;
} v32_rate_phase_t;
typedef struct {
    int16_t i[26],q[26];
    unsigned pos,clock,silence,role,lab_e,locked,offset,acquire_count;
    uint32_t carrier;
    uint32_t metric[10];
    v32_rate_phase_t candidate;
    unsigned event,word,last_r,last_e,r_count,e_count;
} v32_rate_rx_t;
void v32_rate_rx_init(v32_rate_rx_t *s,unsigned sending_role,unsigned lab_e);
void v32_rate_rx_push(v32_rate_rx_t *s,int8_t sample);
#endif
