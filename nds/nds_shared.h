#ifndef BAUD_NDS_SHARED_H
#define BAUD_NDS_SHARED_H
#include <stdint.h>
#define REG8(a) (*(volatile uint8_t *)(a))
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG32(a) (*(volatile uint32_t *)(a))
#define NDS_RING 4096u
#define NDS_LEAD 1024u
#define NDS_MAGIC 0x42415544u
/* This region is outside both executable images and both stacks. The
 * ARM9 runs with D-cache disabled; all inter-core fields are single-writer. */
typedef struct {
    uint32_t magic,ready,playing,read,write,underruns;
    uint32_t stage, samples, audio_hash, passed, profile, calls, errors;
    uint32_t v8, info, probe, sync, primary, down, cp, p4, data;
    uint32_t up_frames,up_bytes,up_hash,down_frames,down_bytes,down_hash;
    uint32_t tx_missed,queue_peak,work_ticks,work_max,blocks;
    int8_t left[NDS_RING],right[NDS_RING];
} nds_shared_t;
#define SH (*(volatile nds_shared_t *)0x02380000u)
#endif
