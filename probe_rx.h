#ifndef BAUD_PROBE_RX_H
#define BAUD_PROBE_RX_H
#include <stdint.h>
#define PROBE_BINS 25
#define PROBE_BLOCK 164
/* Five bins at a time, five blocks, ~100 ms. 21 carriers and four
 * specified gaps. Fixed local windows, independent of TX phase. */
typedef struct {
    int32_t a[5],b[5];
    uint32_t energy[PROBE_BINS];
    unsigned group,pos,done;
} probe_rx_t;
typedef struct {
    uint32_t signal,notches,min,max;
    unsigned valid;
} probe_result_t;
void probe_rx_init(probe_rx_t *r);
void probe_rx_push(probe_rx_t *r,int sample);
void probe_rx_result(const probe_rx_t *r,probe_result_t *out);
#endif
