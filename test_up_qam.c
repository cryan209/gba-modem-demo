#include "up_qam_rx.h"
#include "modem_tones.h"
#include "protocol_fixture.h"
#include "rrc_tables.h"
#include "up_varied.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#define PI 3.14159265358979323846
static uint32_t rng=0x985abcde;
static unsigned rnd(void){rng=rng*1664525u+1013904223u;return rng;}
static const int16_t levels[20]={596,1789,2982,4175,5368,6561,7754,8947,10140,11333,12526,13719,14912,16105,17298,18491,19684,20876,22069,23262};
/* Independent scalar complex FIR transmitter, new arbitrary QAM points,
 * different carrier origins/gains; the receiver is never given these
 * data symbols. The all-ones B1 training vector is shared by design. */
static void varied(unsigned trial,unsigned fault,unsigned mapped){
    enum {DATA_N=1024};
    int16_t data[DATA_N][2];
    for(unsigned k=0;k<DATA_N;k++)for(unsigned j=0;j<2;j++){
        unsigned a=rnd()>>16;data[k][j]=mapped?varied_up[trial][k][j]:(a&32)?levels[a%20]:-levels[a%20];
    }
    int16_t hist[21][2]={{0}};
    up_qam_rx_t r;up_qam_init(&r);
    unsigned clock=RATE,idx=0,n=0;
    double amp=.62+.012*(trial%8),phi=trial*.413;
    for(unsigned stage=0;stage<2;stage++){
        if(stage)up_qam_data(&r);
        clock=RATE;idx=0;
        unsigned count=stage?(mapped?DATA_N:512):UP_B1_N;
        for(unsigned t=0;t<(count*64+24)/25;t++,n++){
            if(clock>=RATE){
                clock-=RATE;assert(idx<count);
                for(unsigned k=20;k;k--){hist[k][0]=hist[k-1][0];hist[k][1]=hist[k-1][1];}
                hist[0][0]=stage?data[idx][0]:UP_B1_IQ[idx][0];
                hist[0][1]=stage?data[idx][1]:UP_B1_IQ[idx][1];idx++;
            }
            double i=0,q=0;const int16_t *f=rrc_primary[clock>>7];
            for(unsigned k=0;k<21;k++){i+=hist[k][0]*f[k]/16384.0;q+=hist[k][1]*f[k]/16384.0;}
            double th=phi+n*2*PI*1828.571428571/RATE;
            int sample=(int)lrint(amp*(i*cos(th)-q*sin(th))/2)+(int)(rnd()%5)-2;
            if((fault==1&&!stage)||(fault==2&&stage))sample=0;
            up_qam_push(&r,sample);
            clock+=3200;
        }
    }
    if(!fault){
        uint32_t hash=2166136261u;
        for(unsigned k=0;k<r.good+r.bad;k++)for(unsigned j=0;j<2;j++)hash=(hash^(uint16_t)data[k][j])*16777619u;
        if(r.hash!=hash||r.bad||r.b1_bad||r.failed)fprintf(stderr,"varied trial %u: B1 %u/%u data %u/%u hash %08x/%08x fail %u\n",trial,r.b1_good,r.b1_bad,r.good,r.bad,r.hash,hash,r.failed);
        assert(r.b1_good==26&&!r.b1_bad&&!r.bad&&!r.failed&&r.good==(mapped?1011:499)&&r.hash==hash);
        if(mapped){
            uint32_t input=0x98765432u+trial,hash=2166136261u;
            for(unsigned n=0;n<r.bits.bytes;n++){input=input*1664525u+1013904223u;hash=(hash^(input>>24))*16777619u;}
            assert(r.bits.frames==126&&r.bits.bytes==1228&&!r.bits.bad&&!r.bits.trellis_bad&&r.bits.hash==hash);
        }
    }else assert(r.failed||r.b1_bad);
}
static unsigned axis_index(int x){
    unsigned a=x<0?-x:x,k=(a*55u)>>16;
    return x<0?19-k:20+k;
}
static void reject_mapping(void){
    up_bits_t r;up_bits_init(&r);
    /* First even symbol is valid, but rotating the odd symbol 90 degrees
     * changes its required parity: hard trellis must reject the frame. */
    for(unsigned k=0;k<8;k++){
        int i=varied_up[0][k][0],q=varied_up[0][k][1];
        if(k==1){int tmp=i;i=q;q=-tmp;}
        up_bits_symbol(&r,axis_index(i),axis_index(q));
    }
    assert(r.trellis_bad==1&&!r.bytes&&!r.frames);
    up_bits_init(&r);
    for(unsigned k=0;k<8;k++){
        if(k==0)up_bits_symbol(&r,0,0);
        else up_bits_symbol(&r,axis_index(varied_up[0][k][0]),axis_index(varied_up[0][k][1]));
    }
    assert(r.bad==1&&!r.bytes&&!r.frames);
}
int main(void){
    reject_mapping();
    modem_tones_t s={0};up_qam_rx_t r;tones_reset(&s);tones_enter(&s,DONE);tones_enter(&s,UP_E);
    for(unsigned k=0;k<stage_samples[UP_E];k++)tones_render(&s);
    up_qam_init(&r);
    unsigned stages[]={UP_B1,UP_DATA};
    for(unsigned j=0;j<2;j++){
        tones_enter(&s,stages[j]);if(j)up_qam_data(&r);
        for(unsigned k=0;k<stage_samples[stages[j]];k++){tones_render(&s);up_qam_push(&r,s.line_value);}
    }
    assert(r.b1_good==26&&!r.b1_bad&&r.good==6387&&!r.bad&&!r.failed&&r.hash==0x4fd721bfu);
    assert(r.bits.frames==798&&r.bits.bytes==7780&&r.bits.flags==7780&&!r.bits.bad&&!r.bits.trellis_bad&&r.bits.hash==0xc0ff6b95u);
    puts("Recovered 7780 HDLC flag bytes from 798 actual 78-bit frames");
    puts("Native live fixed-point waveform: 26 held-out B1 and 6387 data constellation points exact");
    for(unsigned t=0;t<16;t++)for(unsigned f=0;f<3;f++)varied(t,f,0);
    for(unsigned t=0;t<4;t++)varied(t,0,1);
    puts("4 independent native V.34 payloads: 4912 decoded pseudorandom bytes exact");
    puts("16 independent arbitrary QAM transmissions: 7984 exact data symbols, 32 mute controls");
}
