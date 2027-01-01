/* Independent source uses floating point pulse shaping and bit-serial
 * coding rather than the cartridge's fixed-point TX. Known byte payloads
 * are compared directly against every received byte. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <assert.h>
#include "v32_rate_rx.h"
#include "v32_qam_rx.h"
#include "v32_fixture.h"
#define PI 3.14159265358979323846
typedef struct {double i,q;} point_t;
static double pulse(double t){
    const double a=.25;
    if(fabs(t)<1e-9)return 1+a*(4/PI-1);
    if(fabs(fabs(t)-1/(4*a))<1e-9)return a/sqrt(2)*((1+2/PI)*sin(PI/(4*a))+(1-2/PI)*cos(PI/(4*a)));
    return (sin(PI*t*(1-a))+4*a*t*cos(PI*t*(1+a)))/(PI*t*(1-16*a*a*t*t));
}
static unsigned serial_scramble(uint32_t *hist,unsigned role,unsigned b){
    unsigned q=(b^(*hist>>(role?4:17))^(*hist>>22))&1;
    *hist=((*hist<<1)|q)&0x7fffff;return q;
}
static unsigned rate_word(point_t *p,unsigned n,uint32_t *hist,unsigned role,unsigned *diff,unsigned word){
    /* Differential rotation table expressed independently as quarter turns. */
    static const unsigned rotation[4]={1,2,0,3};
    static const unsigned q2phase[4]={0,3,1,2},phase2q[4]={0,2,3,1};
    for(unsigned j=0;j<16;j+=2){
        unsigned b=serial_scramble(hist,role,(word>>j)&1);
        b|=serial_scramble(hist,role,(word>>(j+1))&1)<<1;
        *diff=phase2q[(q2phase[*diff]+rotation[b])&3];
        p[n++]=(point_t){v32_map_4800[2*(*diff)],v32_map_4800[2*(*diff)+1]};
    }
    return n;
}
static unsigned data(point_t *p,unsigned n,uint32_t *hist,unsigned role,unsigned *diff,unsigned *conv,const uint8_t *bytes,unsigned bits){
    static const uint8_t trellis[8][4]={{0,2,3,1},{4,7,5,6},{1,3,2,0},{7,4,6,5},{2,0,1,3},{6,5,7,4},{3,1,0,2},{5,6,4,7}};
    for(unsigned j=0;j<bits;j+=6){
        unsigned q=0;for(unsigned k=0;k<6;k++)q|=serial_scramble(hist,role,bytes?((bytes[(j+k)>>3]>>((j+k)&7))&1):1)<<k;
        *diff=(*diff+(q&3))&3;*conv=trellis[*conv][*diff];
        unsigned idx=((q<<1)&0x78)|(*diff<<1)|(*conv>>2);
        p[n++]=(point_t){v32_map_14400[2*idx],v32_map_14400[2*idx+1]};
    }
    return n;
}
static int ulaw(unsigned c){unsigned u=c^255,m=(((u&15)*8+132)<<((u>>4)&7))-132;return u&128?-(int)m:(int)m;}
static void native(void){
    for(unsigned off=0;off<10;off++){
        FILE *f=fopen("reference/v32bis-caller.ulaw","rb");assert(f);
        v32_rate_rx_t r;v32_rate_rx_init(&r,0,0);v32_qam_rx_t q={0};
        for(unsigned i=0;i<off;i++)v32_rate_rx_push(&r,0);
        int ch;
        while((ch=fgetc(f))!=EOF){
            int8_t x=ulaw(ch)/128;
            if(!r.last_e){v32_rate_rx_push(&r,x);if(r.event==V32_RATE_E)v32_qam_rx_init(&q,0,(r.clock+r.offset)%10,r.candidate.scrambler);}
            else{unsigned prev=q.bytes;v32_qam_rx_push(&q,x);if(q.bytes!=prev){assert(prev<sizeof v32_caller_bits&&q.last_byte==v32_caller_bits[prev]);}}
        }
        fclose(f);
        assert(q.b1_good==12&&q.bytes==6517&&q.crc==0x30a7e068);
    }
    puts("Native V.32bis caller: 6517 actual payload bytes exact at each of ten onsets, up to end-of-carrier hard-decision failure.");
}
static void waveform(unsigned role,unsigned off,unsigned flavor){
    enum {N=1536};
    uint8_t payload[N];uint32_t random=0x67a92f12u+role*13+off;
    for(unsigned i=0;i<N;i++){random=random*1664525u+1013904223u;payload[i]=(uint8_t)(random>>16);}
    point_t p[3000];unsigned n=0,diff=off&3,conv=0;uint32_t hist=0x345632u;
    for(unsigned i=0;i<20;i++)n=rate_word(p,n,&hist,role,&diff,0xffff);
    n=rate_word(p,n,&hist,role,&diff,0x9ff0);n=rate_word(p,n,&hist,role,&diff,0x9ff0);n=rate_word(p,n,&hist,role,&diff,0x999f);
    n=data(p,n,&hist,role,&diff,&conv,NULL,128*6);
    n=data(p,n,&hist,role,&diff,&conv,payload,N*8);
    /* Finite captured stream continues with additional marks to let all
     * independent matched-filter windows complete without end clipping. */
    n=data(p,n,&hist,role,&diff,&conv,NULL,32*6);
    v32_rate_rx_t r;v32_rate_rx_init(&r,role,0);v32_qam_rx_t q={0};
    for(unsigned t=0;t<off;t++)v32_rate_rx_push(&r,0);
    for(unsigned t=0;t<(n+4)*10/3;t++){
        double center=t*.3,re=0,im=0;int mid=(int)center;
        for(int k=mid-5;k<=mid+5;k++)if(k>=0&&(unsigned)k<n){double v=pulse(center-k);re+=p[k].i*v;im+=p[k].q*v;}
        double phase=2*PI*1800*t/8000+off*.47,amp=4.5+(off%3)*.7;
        int x=(int)lrint(amp*(re*cos(phase)-im*sin(phase)));
        if(x>127)x=127;if(x< -127)x=-127;
        if(flavor&&q.bytes>=128)x=0;
        if(!r.last_e){v32_rate_rx_push(&r,(int8_t)x);if(r.event==V32_RATE_E)v32_qam_rx_init(&q,role,(r.clock+r.offset)%10,r.candidate.scrambler);}
        else{
            unsigned prev=q.bytes;v32_qam_rx_push(&q,(int8_t)x);
            if(q.bytes!=prev&&prev<N&&(!flavor||prev<128)){
                if(q.last_byte!=payload[prev]){fprintf(stderr,"Mismatch role%u off%u byte%u got%x exp%x\n",role,off,prev,q.last_byte,payload[prev]);exit(1);}
            }
            if(!flavor&&q.bytes==N)break;
        }
    }
    if(!flavor&&q.bytes!=N){fprintf(stderr,"Decode failure role%u off%u rate%04x state%u sym%u B1%u bytes%u gain%d/%d\n",role,off,r.last_e,q.state,q.symbol,q.b1_good,q.bytes,q.inverse_i,q.inverse_q);exit(1);}
    if(flavor)assert(q.bytes>=128&&q.bytes<=144&&q.state==QAM_FAIL);
}
int main(void){
    native();
    for(unsigned role=0;role<2;role++)for(unsigned off=0;off<10;off++){waveform(role,off,0);waveform(role,off,1);}
    puts("20 independent randomized payloads (30720 bytes) and 20 muted-path controls passed.");
}
