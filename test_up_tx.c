#include "up_tx_impl.h"
#include "up_payload_source.h"
#include "protocol_fixture.h"
#include "up_varied.h"
#include <assert.h>
#include <stdio.h>
static void check(const uint8_t *input,unsigned bytes,const int16_t (*expected)[2],unsigned n){
    up_tx_t t;up_tx_reset(&t);
    for(unsigned i=0;i<n;i++){
        if(!(i&7)){
            for(unsigned step=0;step<8;step++)up_tx_tick(&t,input,bytes);
            assert(t.work==0);
        }
        int16_t re,im;up_tx_symbol(&t,i,&re,&im);
        if(re!=expected[i][0]||im!=expected[i][1])fprintf(stderr,"index %u got %d,%d expected %d,%d\n",i,re,im,expected[i][0],expected[i][1]);
        assert(re==expected[i][0]&&im==expected[i][1]);
    }
    assert(!t.missed&&t.prepared==n/8&&t.bitpos==n/8*78);
}
int main(void){
    check(up_source,sizeof up_source,UP_DATA_IQ,UP_DATA_N);
    for(unsigned trial=0;trial<4;trial++){
        uint8_t input[1248];uint32_t rng=0x98765432u+trial;
        for(unsigned n=0;n<sizeof input;n++){rng=rng*1664525u+1013904223u;input[n]=rng>>24;}
        check(input,sizeof input,varied_up[trial],1024);
    }
    puts("Live TX: 10496 independent native constellation points exact");
}
