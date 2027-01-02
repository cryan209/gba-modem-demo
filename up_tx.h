#ifndef BAUD_UP_TX_H
#define BAUD_UP_TX_H
#include <stdint.h>
/* Compact constellation indices rather than two 16-bit coordinates.
 * 1024 frames fit the same 16 KiB as the prior 512-frame DMA ring. */
#define UP_TX_RING 1024u
typedef struct {
    uint32_t hist,bitpos,rank;
    uint16_t quartet[2],a,b;
    uint8_t z,state,epoch,work;
    uint32_t prepared,consumed,missed;
    uint16_t iq[UP_TX_RING][8];
} up_tx_t;
#endif
