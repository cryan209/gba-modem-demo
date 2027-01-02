/* Generate the independent native-encoder test fixture. Example:
 * cc -O2 -I /opt/homebrew/include -I ../v90modem/spandsp-master/src \
 *    gen_up_varied.c ../v90modem/spandsp-master/src/.libs/libspandsp.a \
 *    -lm -o /tmp/gen-up-varied
 * /tmp/gen-up-varied > up_varied.h
 */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <assert.h>
#include <math.h>
#include "spandsp.h"
#include "spandsp/private/bitstream.h"
#include "spandsp/private/power_meter.h"
#include "spandsp/private/logging.h"
#include "spandsp/private/v34.h"
static unsigned rng,bitn,byte;
static int get(void *u){
    (void)u;
    if(!(bitn&7)){rng=rng*1664525u+1013904223u;byte=rng>>24;}
    return (byte>>(bitn++&7))&1;
}
int main(){puts("/* Independent native V.34 transmitter, deterministic non-idle input. */");
puts("static const int16_t varied_up[4][1024][2]={");
for(unsigned t=0;t<4;t++){
    rng=0x98765432u+t;bitn=0;
    v34_state_t *v=v34_init(NULL,3200,31200,true,true,get,NULL,NULL,NULL);
    assert(v&&v34_v90_begin_tx_data(v,13,0,0,0,NULL)==0);
    for(int i=0;i<128;i++)v->tx.current_getbaud(v);
    puts("{");
    for(int i=0;i<1024;i++){complexf_t z=v->tx.current_getbaud(v);printf("{%d,%d},\n",(int)lrintf(z.re*16383/4.4843f),(int)lrintf(z.im*16383/4.4843f));}
    puts("},");v34_free(v);
}
puts("};");
}
