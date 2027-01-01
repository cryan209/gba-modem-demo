/* Check exact decoded body+CRC, then independent continuously phased
 * BPSK signals and production-engine G.711 reference calls. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "modem_tones.h"
#include "info_rx.h"
#include "protocol_fixture.h"

static unsigned seed=1234567;
static unsigned rng(void){seed=seed*1664525u+1013904223u;return seed;}
static unsigned crc_step(unsigned crc,unsigned b){return (crc>>1)^(((crc^b)&1)?0x8408:0);}
static void exact(const info_rx_t *r,const uint8_t *b,unsigned len){
    assert(r->valid && !r->crc && r->target==len-16);
    for(unsigned i=0;i<r->target;i++)assert(((r->body[i>>3]>>(i&7))&1u)==b[i+12]);
}
static void random_frame(uint8_t *b,unsigned len){
    unsigned crc=0xffff;
    for(unsigned i=0;i<12;i++)b[i]=(0xf72u>>(11-i))&1;
    for(unsigned i=12;i<len-20;i++){b[i]=rng()>>31;crc=crc_step(crc,b[i]);}
    for(unsigned i=0;i<16;i++)b[len-20+i]=(crc>>i)&1;
    for(unsigned i=len-4;i<len;i++)b[i]=1;
}
static void independent(const uint8_t *bits,unsigned len,unsigned hz,unsigned trial,unsigned fault,info_rx_t *r){
    /* Independent rectangular-pulse DPSK, random initial phase and gain,
       optional same-channel 1800Hz pilot, noise and preamble delay. */
    uint8_t b[112];memcpy(b,bits,len);
    if(fault==1)b[14]^=1; /* stale CRC */
    if(fault==2)b[len-1]=0; /* malformed fill */
    unsigned rate=8192,delay=trial%13,previous=99999,sign=0;
    double amp=45+(trial%5)*8,phase=trial*.37,pi=3.141592653589793;
    info_rx_init(r,rate,hz,len,(600+rate-delay*600)%rate);
    for(unsigned n=0;n<delay+((len+12)*rate+599)/600;n++){
        int sample=0;
        if(n>=delay){
            unsigned j=(n-delay)*600/rate;
            if(j!=previous){sign^=j<4?1:j-4<len?b[j-4]:0;previous=j;}
            if(j<len+4)sample=(int)((sign?-amp:amp)*cos(2*pi*hz*(n-delay)/rate+phase));
            if(hz==2400)sample+=(int)(10*cos(2*pi*1800*(n-delay)/rate));
            sample+=(int)(rng()%7)-3;
        }
        info_rx_push(r,fault==3?0:sample);
    }
}
static int ulaw(int b){
    unsigned c=(unsigned)b^255;int n=(((c&15)*8+132)<<((c>>4)&7))-132;
    return (c&128?-1:1)*((n+128)/256);
}
static unsigned captures(void){
    static const struct {const char *file;unsigned hz,len;const char *hex;} v[]={
        {"v34-caller",1200,109,"00006458b08141030700781e"},
        {"v90-caller",2400,70,"00c0090d003727"},
        {"v90-answerer",1200,62,"ff2b68055610"},
        {"v90-answerer",1200,109,"00006458b081410300407411"},
        {"v92-caller",2400,70,"00c089fdbfaf1a"},
        {"v92-answerer",1200,62,"ffab6805ba1c"},
        {"v92-answerer",1200,109,"00006458b081410700201311"}
    };
    unsigned total=0;
    for(unsigned j=0;j<sizeof v/sizeof *v;j++){
        char path[128];snprintf(path,sizeof path,"reference/%s.ulaw",v[j].file);
        FILE *f=fopen(path,"rb");assert(f);
        unsigned hits=0;
        for(unsigned ph=0;ph<14;ph++){
            info_rx_t r;info_rx_init(&r,8000,v[j].hz,v[j].len,ph*600);
            rewind(f);int b;unsigned n=0;
            while((b=fgetc(f))!=EOF && n++<9*8000){info_rx_push(&r,ulaw(b));if(r.valid)break;}
            if(r.valid){
                char got[32];
                for(unsigned x=0;x<(r.target+7)/8;x++)sprintf(got+2*x,"%02x",r.body[x]);
                assert(!strcmp(got,v[j].hex));
                hits++;
            }
        }
        fclose(f);assert(hits>=8);total+=hits;
        printf("Original %s %u-bit INFO: %u/14 timing passes, exact body+CRC %s\n",v[j].file,v[j].len,hits,v[j].hex);
    }
    return total;
}
int main(void){
    static const unsigned stages[]={INFO_A0,INFO_D0,INFO_A1,INFO_D1},lens[]={49,62,70,109};
    static const uint8_t *const bits[]={INFO0A,INFO0D,INFO1A,INFO1D};
    for(unsigned j=0;j<4;j++){
        unsigned hz=j&1?1200:2400;
        for(unsigned off=1;off<14;off++){
            modem_tones_t m;info_rx_t r;
            tones_reset(&m);tones_enter(&m,stages[j]);info_rx_init(&r,RATE,hz,lens[j],off*600);
            for(unsigned n=0;n<stage_samples[stages[j]];n++)info_rx_push(&r,tones_render(&m));
            exact(&r,bits[j],lens[j]);
        }
        for(unsigned k=0;k<20;k++){
            uint8_t frame[112];info_rx_t r;random_frame(frame,lens[j]);
            for(unsigned fault=0;fault<4;fault++){
                independent(frame,lens[j],hz,k,fault,&r);
                if(fault)assert(!r.valid);
                else exact(&r,frame,lens[j]);
            }
        }
    }
    printf("52 fixture timing cases, 80 independent random bodies and 240 malformed/muted controls PASS\n");
    printf("7 original INFO frames, %u timing hypotheses recovered byte-exact\n",captures());
}
