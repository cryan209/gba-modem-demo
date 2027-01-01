#ifndef BAUD_INFO_MONITOR_H
#define BAUD_INFO_MONITOR_H
#include "info_rx.h"
#define INFO_LANES 2
#define INFO_GROUPS 4
#define INFO_TIMINGS 3
/* Four expected Phase 2 frame *formats*, no timestamps or expected data.
 * A group stops after the first CRC-valid frame. This is a bounded
 * monitor, not a general streaming/retry parser or live call controller. */
typedef struct {
    uint32_t stamp;
    unsigned length;
    uint8_t body[12];
} info_event_t;
typedef struct {
    info_rx_t rx[INFO_GROUPS][INFO_TIMINGS];
    info_event_t event[INFO_GROUPS];
    unsigned mask,mode,mute;
} info_monitor_t;
void info_monitor_init(info_monitor_t *m,unsigned mode);
void info_monitor_push(info_monitor_t *m,int a,int b,uint32_t stamp);
#endif
