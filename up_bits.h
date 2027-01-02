#ifndef BAUD_UP_BITS_H
#define BAUD_UP_BITS_H
#include <stdint.h>
typedef struct {
    uint32_t hist,hash,recent,bytes,frames,bad,trellis_bad,flags;
    uint16_t points[8];
    uint32_t shell;
    uint16_t iq[4];
    uint8_t pos,z,state,epoch,partial,residue,work;
} up_bits_t;
void up_bits_init(up_bits_t *r);
unsigned up_bits_step(up_bits_t *r);
void up_bits_symbol(up_bits_t *r,unsigned i,unsigned q);
#endif
