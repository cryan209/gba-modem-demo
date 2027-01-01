/* Independent float pulse source, arbitrary phase/onset, and native
 * v90modem PCM captures. No GBA TX schedule, symbol or phase metadata
 * enters the receiver. */
#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <math.h>
#include "v32_rate_rx.h"
typedef struct {double i,q;} point_t;
static double pulse(double t){
    const double a=.25,pi=3.14159265358979323846;
    if(fabs(t)<1e-9)return 1+a*(4/pi-1);
    if(fabs(fabs(t)-1/(4*a))<1e-9)
        return a/sqrt(2)*((1+2/pi)*sin(pi/(4*a))+(1-2/pi)*cos(pi/(4*a)));
    return (sin(pi*t*(1-a))+4*a*t*cos(pi*t*(1+a)))/(pi*t*(1-16*a*a*t*t));
}
static int ulaw(unsigned c){
    unsigned u=c^255,m=(((u&15)*8+132)<<((u>>4)&7))-132;
    return u&128?-(int)m:(int)m;
}
static void native_cases(void){
    for(unsigned role=0;role<2;role++)for(unsigned offset=0;offset<10;offset++){
        const char *name=role?"reference/v32bis-answerer.ulaw":"reference/v32bis-caller.ulaw";
        FILE *f=fopen(name,"rb");assert(f);
        v32_rate_rx_t s;v32_rate_rx_init(&s,role,0);
        for(unsigned i=0;i<offset;i++)v32_rate_rx_push(&s,0);
        unsigned count=0;int c;
        while((c=fgetc(f))!=EOF){
            v32_rate_rx_push(&s,(int8_t)(ulaw((unsigned)c)/128));
            if(s.event==V32_RATE_R)assert(s.word==(count++?0x9990:0x9ff0));
            if(s.event==V32_RATE_E)assert(s.word==0x999f);
        }
        fclose(f);assert(count==role+1&&s.e_count==1&&s.last_e==0x999f);
    }
    puts("20 independent native v90modem captured waveform offsets: R/R3 and single E decoded exactly.");
}
static void push_word(point_t *p,unsigned *n,uint32_t *history,unsigned role,point_t *z,uint16_t w){
    for(unsigned j=0;j<16;j+=2){
        unsigned dibit=0;
        for(unsigned k=0;k<2;k++){
            unsigned bit=((w>>(j+k))^(*history>>(role?4:17))^(*history>>22))&1;
            *history=((*history<<1)|bit)&0x7fffff;dibit|=bit<<k;
        }
        /* Independently express the four differential rotations. */
        double i=z->i,q=z->q;
        if(dibit==0){z->i=-q;z->q=i;}
        else if(dibit==1){z->i=-i;z->q=-q;}
        else if(dibit==3){z->i=q;z->q=-i;}
        p[(*n)++]=*z;
    }
}
static void waveform(unsigned role,unsigned offset,unsigned flavor,unsigned *rc,unsigned *ec){
    point_t p[256],z={-6,-2};unsigned n=0;uint32_t hist=0x345632;
    /* 96 symbols of scrambled marks; scrambler and timing are unknown
     * to the receiver. Follow with the exact number of rate words. */
    for(unsigned i=0;i<12;i++)push_word(p,&n,&hist,role,&z,0xffff);
    uint16_t r=flavor==3?0x8d91:0x8d90,e=flavor==4?0x9d9f:flavor==5?0x999f:0x8d9f;
    if(flavor==2){push_word(p,&n,&hist,role,&z,0x9990);push_word(p,&n,&hist,role,&z,r);}
    else {push_word(p,&n,&hist,role,&z,r);if(flavor!=1)push_word(p,&n,&hist,role,&z,r);}
    push_word(p,&n,&hist,role,&z,e); /* only one E */
    for(unsigned i=0;i<8;i++)push_word(p,&n,&hist,role,&z,0xffff);
    v32_rate_rx_t s;v32_rate_rx_init(&s,role,0);*rc=*ec=0;
    for(unsigned i=0;i<offset;i++)v32_rate_rx_push(&s,0);
    const double pi=3.14159265358979323846;
    for(unsigned t=0;t<(n+4)*10/3;t++){
        double center=t*.3,re=0,im=0;
        int mid=(int)center;
        for(int k=mid-4;k<=mid+4;k++)if(k>=0&&(unsigned)k<n){
            double v=pulse(center-k);re+=p[k].i*v;im+=p[k].q*v;
        }
        double phase=2*pi*1800*t/8000+offset*.47;
        int sample=(int)lrint(4*(re*cos(phase)-im*sin(phase)));
        if(sample>127)sample=127;if(sample< -127)sample=-127;
        v32_rate_rx_push(&s,(int8_t)sample);
        if(s.event==V32_RATE_R){(*rc)++;if(flavor==0||flavor>=4)assert(s.word==0x8d90);}
        if(s.event==V32_RATE_E){(*ec)++;if(flavor==0)assert(s.word==0x8d9f);}
    }
}
int main(void){
    native_cases();
    unsigned cases=0;
    for(unsigned role=0;role<2;role++)for(unsigned off=0;off<10;off++)for(unsigned f=0;f<6;f++){
        unsigned r,e;waveform(role,off,f,&r,&e);
        if(f==0){if(r!=1||e!=1){fprintf(stderr,"valid role%u offset%u R%u E%u\n",role,off,r,e);return 1;}}
        else if(e||((f==1||f==2||f==3)&&r)){
            fprintf(stderr,"negative role%u offset%u flavor%u R%u E%u\n",role,off,f,r,e);return 2;
        }
        cases++;
    }
    printf("%u independent alternate-rate, single/mismatched R and invalid E waveform cases passed.\n",cases);
}
