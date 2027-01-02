#ifndef BAUD_UP_TX_H
#define BAUD_UP_TX_H
#include <stdint.h>
/* FIFO-polled fallback prepares the full finite demo input on-device
 * during earlier phases, since its per-four-sample budget is tighter. */
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__) && !defined(GBA_AUDIO_DMA)
#define UP_TX_RING 1024u
#else
#define UP_TX_RING 512u
#endif
typedef struct {
    uint32_t hist,bitpos,rank;
    uint16_t quartet[2],a,b;
    uint8_t z,state,epoch,work;
    uint32_t prepared,consumed,missed;
    uint32_t iq[UP_TX_RING][8];
} up_tx_t;
#endif
