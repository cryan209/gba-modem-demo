/* Independent harmonic generation, actual production modulator output,
 * and native G.711 Sd/Sbar located by a codeword-domain pattern oracle. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "modem_tones.h"
#include "sync_rx.h"
static uint32_t seed=23092;
static uint32_t random32(void){seed=seed*1664525u+1013904223u;return seed;}
static void synthetic(void){
    const double freq[2][2]={{1828.571428571,3428.571428571},{1333.333333333,4000}};
    for(unsigned lane=0;lane<2;lane++)for(unsigned trial=0;trial<40;trial++){
        unsigned cut=lane?394:328,bar=lane?50:41;
        double phi[2]={(random32()%360)*.017453292519943,(random32()%360)*.017453292519943};
        double amp=12+(trial%7)*3;
        for(unsigned fault=0;fault<7;fault++){
            sync_rx_t r;sync_rx_init(&r,lane,cut,bar);
            for(unsigned n=0;n<cut+bar;n++){
                unsigned reverse=n>=cut+(lane?0:25);
                double a=amp*cos(6.283185307179586*freq[lane][0]*n/8192+phi[0]);
                double b=.65*amp*cos(6.283185307179586*freq[lane][1]*n/8192+phi[1]);
                if(reverse&&fault!=3)a=-a;
                if(reverse&&fault!=3&&fault!=4)b=-b;
                if(fault==5&&n>=cut)b=0;
                if(fault==1)a=b=0; /* muted S and bar */
                if(fault==2)b=0;   /* carrier only */
                int sample=fault==6?(int)(random32()%127)-63:(int)lrint(a+b)+(int)(random32()%3)-1;
                sync_rx_push(&r,sample);
            }
            if(!fault|| (lane&&fault==4)){if(!r.s||!r.bar){fprintf(stderr,"positive lane %u trial %u fault %u s/bar %u/%u\n",lane,trial,fault,r.s,r.bar);assert(0);}}
            else if(r.bar){fprintf(stderr,"false lane %u trial %u fault %u\n",lane,trial,fault);assert(0);}
        }
    }
    puts("80 independent phase/amplitude cases, digital harmonic-phase controls and 440 negative controls PASS");
}
static void fixture(void){
    unsigned stages[2][2]={{UP_S,UP_SBAR},{SD,SD_BAR}};
    for(unsigned lane=0;lane<2;lane++)for(unsigned fault=0;fault<4;fault++){
        modem_tones_t m;sync_rx_t r;tones_reset(&m);
        sync_rx_init(&r,lane,stage_samples[stages[lane][0]],stage_samples[stages[lane][1]]);
        for(unsigned k=0;k<2;k++){
            tones_enter(&m,fault==3&&k?stages[lane][0]:stages[lane][k]);
            for(unsigned n=0;n<stage_samples[stages[lane][k]];n++){
                int x=tones_render(&m);
                sync_rx_push(&r,(fault==1&&!k)||(fault==2&&k)?0:x);
            }
        }
        assert(r.s==(fault!=1));
        assert(r.bar==(fault==0));
    }
}
static int linear(unsigned u){
    unsigned c=u^255,mag=(((c&15)*8+132)<<((c>>4)&7))-132;return c&128?-(int)mag:(int)mag;
}
static int expand(unsigned u){int v=linear(u);return v<0?-((-v+128)>>8):(v+128)>>8;}
static void native(void){
    const char *modes[]={"v90","v92"};
    static uint8_t raw[100000];
    for(unsigned m=0;m<2;m++){
        char path[128];snprintf(path,sizeof path,"reference/%s-answerer.ulaw",modes[m]);
        FILE *f=fopen(path,"rb");assert(f);unsigned count=(unsigned)fread(raw,1,sizeof raw,f);fclose(f);
        unsigned start=0;
        /* Full, independent 384+48 DS0 symbol sequence verification;
         * no capture time or expected magnitude encoded. */
        for(unsigned i=0;i+432<=count;i++){
            int w=linear(raw[i]);if(w<100)continue;
            int pat[]={w,0,w,-w,0,-w};unsigned j=0;
            for(;j<432;j++)if(linear(raw[i+j])!=(j<384?pat[j%6]:-pat[j%6]))break;
            if(j==432){start=i;break;}
        }
        assert(start);
        for(unsigned fault=0;fault<3;fault++){
            sync_rx_t r;unsigned cut=(384*128+124)/125,end=(432*128+124)/125;
            sync_rx_init(&r,1,cut,end-cut);
            for(unsigned n=0;n<end;n++){
                unsigned k=n*125/128;int v=expand(raw[start+k]);
                if(k>=384){if(fault==1)v=0;else if(fault==2)v=-v;}
                sync_rx_push(&r,v);
            }
            assert(r.s&&r.bar==(fault==0));
        }
        printf("Native %s genuine Sd/Sbar: 432 DS0 exact at sample %u, reversal accepted and two bad bars rejected\n",modes[m],start);
    }
}
int main(void){fixture();synthetic();native();}
