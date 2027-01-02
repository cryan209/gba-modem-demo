#include "up_qam_rx.h"
#include "modem_tones.h"
#include "protocol_fixture.h"
#include "rrc_tables.h"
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
static void varied(unsigned trial,unsigned fault){
    enum {DATA_N=512};
    int16_t data[DATA_N][2];
    for(unsigned k=0;k<DATA_N;k++)for(unsigned j=0;j<2;j++){
        unsigned a=rnd()>>16;data[k][j]=(a&32)?levels[a%20]:-levels[a%20];
    }
    int16_t hist[21][2]={{0}};
    up_qam_rx_t r;up_qam_init(&r);
    unsigned clock=RATE,idx=0,n=0;
    double amp=.62+.012*(trial%8),phi=trial*.413;
    for(unsigned stage=0;stage<2;stage++){
        if(stage)up_qam_data(&r);
        clock=RATE;idx=0;
        unsigned count=stage?DATA_N:UP_B1_N;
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
        assert(r.b1_good==26&&!r.b1_bad&&!r.bad&&!r.failed&&r.good==499&&r.hash==hash);
    }else assert(r.failed||r.b1_bad);
}
int main(void){
    modem_tones_t s={0};up_qam_rx_t r;tones_reset(&s);tones_enter(&s,DONE);tones_enter(&s,UP_E);
    for(unsigned k=0;k<stage_samples[UP_E];k++)tones_render(&s);
    up_qam_init(&r);
    unsigned stages[]={UP_B1,UP_DATA};
    for(unsigned j=0;j<2;j++){
        tones_enter(&s,stages[j]);if(j)up_qam_data(&r);
        for(unsigned k=0;k<stage_samples[stages[j]];k++){tones_render(&s);up_qam_push(&r,s.line_value);}
    }
    assert(r.b1_good==26&&!r.b1_bad&&r.good==6387&&!r.bad&&!r.failed&&r.hash==0x4fd721bfu);
    puts("Native live fixed-point waveform: 26 held-out B1 and 6387 data constellation points exact");
    for(unsigned t=0;t<16;t++)for(unsigned f=0;f<3;f++)varied(t,f);
    puts("16 independent arbitrary QAM transmissions: 7984 exact data symbols, 32 mute controls");
}
