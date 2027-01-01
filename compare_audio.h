#ifndef BAUD_COMPARE_AUDIO_H
#define BAUD_COMPARE_AUDIO_H
#include <stdint.h>
#include "info_monitor.h"
enum { REF_READY,REF_DIAL,REF_TRAIN,REF_DATA,REF_RELEASE,REF_END };
#define REF_MODES 4
#define REF_PREFIX 12944u
typedef struct {
    const uint8_t *caller,*answerer;
    uint32_t count,connect,ath,up,down;
} ref_call_t;
typedef struct {
    unsigned mode,stage;
    uint32_t t,index,fraction,crc,source_crc,source_count;
    info_monitor_t info;
} compare_t;
void compare_start(compare_t *s,unsigned mode);
void compare_next(compare_t *s,int8_t *a,int8_t *b);
const ref_call_t *compare_reference(unsigned mode);
#endif
