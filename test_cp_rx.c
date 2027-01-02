#include "cp_rx.h"
#include "modem_tones.h"
#include "protocol_fixture.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define PI 3.14159265358979323846
#define N 292
#define SYMBOLS (8*N/2)
static uint32_t seed=0x634bb08;
static unsigned rnd(void){seed=seed*1664525u+1013904223u;return seed;}
static double pulse(double t){
    const double a=.12;
    if(fabs(t)<1e-9)return 1+a*(4/PI-1);
    if(fabs(fabs(t)-1/(4*a))<1e-9)return a/sqrt(2)*((1+2/PI)*sin(PI/(4*a))+(1-2/PI)*cos(PI/(4*a)));
    return (sin(PI*t*(1-a))+4*a*t*cos(PI*t*(1+a)))/(PI*t*(1-16*a*a*t*t));
}
/* Independent reflected CRC, fixed Table 14 single-constellation fields. */
static void crc(uint8_t *b){
    unsigned c=65535;
    for(unsigned p=18;p<273;p++)if(p%17)c=(c>>1)^(((c^b[p])&1)?0x8408:0);
    for(unsigned k=0;k<16;k++)b[273+k]=(c>>k)&1;
}
static void independent(unsigned trial,unsigned fault){
    uint8_t b[N],other[N];memcpy(b,CP_BITS,N);
    unsigned drn=4+trial,mask=0x1fff^(1u<<(trial%13));
    for(unsigned k=0;k<5;k++)b[20+k]=(drn>>k)&1;
    for(unsigned k=0;k<13;k++)b[36+k]=(mask>>k)&1;
    b[153+1+trial%16]^=1;crc(b);
    memcpy(other,b,N);other[20]^=1;crc(other);
    if(fault==1)b[279]^=1;
    if(fault==2)b[68]=1;
    if(fault==3){b[103]=1;crc(b);}
    double x[SYMBOLS],y[SYMBOLS];unsigned reg=rnd()&0x7fffff,last=rnd()&3;
    for(unsigned k=0;k<SYMBOLS;k++){
        unsigned d=0;
        for(unsigned j=0;j<2;j++){
            unsigned n=k*2+j;
            unsigned bit=(fault==4&&n>=N*4?other:b)[n%N];
            unsigned z=(bit^(reg>>22)^(reg>>4))&1;reg=((reg<<1)|z)&0x7fffff;d|=z<<j;
        }
        last=(last+d)&3;
        x[k]=(last>=2?1:-1)*sqrt(.5);y[k]=(last==1||last==2?1:-1)*sqrt(.5);
    }
    cp_rx_t r;cp_rx_init(&r);
    double amp=25+trial%6*3,phi=trial*.413;
    for(unsigned n=0;n<(SYMBOLS*64+24)/25;n++){
        double tt=n*25.0/64-10,ri=0,rq=0;int guess=(int)floor(tt);
        for(int k=guess-11;k<=guess+11;k++){
            if(k<0||k>=SYMBOLS)continue;
            double delay=tt-k;
            if(fabs(delay)<=10.5){double w=pulse(delay);ri+=w*x[k];rq+=w*y[k];}
        }
        double theta=2*PI*1828.571428571*n/8192+phi;
        int sample=(int)lrint(amp*(ri*cos(theta)-rq*sin(theta)))+(int)(rnd()%3)-1;
        if(sample>127)sample=127;if(sample< -128)sample=-128;
        if(fault==5)sample=0;
        cp_rx_push(&r,sample);
    }
    if(!fault){
        uint32_t hash=2166136261u;
        for(unsigned k=18;k<N;k++)hash=(hash^b[k])*16777619u;
        if(r.frames!=6||r.rejected||r.first_hash!=hash)
            fprintf(stderr,"trial %u: %u good %u reject hash %08x expected %08x\n",trial,r.frames,r.rejected,r.first_hash,hash);
        assert(r.frames==6&&!r.rejected&&r.first_hash==hash&&((r.first_header>>2)&31)==drn&&r.first_rate_mask==mask);
    }else if(fault==4)assert(r.frames<6&&r.rejected);
    else assert(!r.frames);
}
int main(void){
    modem_tones_t m={0};tones_reset(&m);
    unsigned stages[]={UP_S3,UP_SBAR3,UP_CPT,UP_CP,UP_CPA};
    const uint8_t *bits[]={CPT_BITS,CP_BITS,CPA_BITS};
    for(unsigned n=0;n<5;n++){
        if(n>2)tones_enter(&m,DONE);
        tones_enter(&m,stages[n]);
        cp_rx_t r;cp_rx_init(&r);
        for(unsigned t=0;t<stage_samples[stages[n]];t++){
            int x=tones_render(&m);
            if(n>=2)cp_rx_push(&r,x);
        }
        if(n>=2){
            uint32_t hash=2166136261u;
            for(unsigned k=18;k<N;k++)hash=(hash^bits[n-2][k])*16777619u;
            printf("stage %u frames %u rejected %u hash %08x header %04x mask %04x\n",stages[n],r.frames,r.rejected,r.first_hash,r.first_header,r.first_rate_mask);
            assert(r.frames==6&&!r.rejected&&r.first_hash==hash);
        }
    }
    for(unsigned t=0;t<16;t++)for(unsigned f=0;f<6;f++)independent(t,f);
    puts("16 independent carrier phases/gains and modified CRC-valid CP frames: 96 exact repeats; 80 CRC/start/unsupported/inconsistent/mute controls");
}
