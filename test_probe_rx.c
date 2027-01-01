/* Independent double precision comb source: no shared TX oscillator, phase
 * tables or amplitude oracle. Also scan actual native G.711 captures. */
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <stdint.h>
#include "probe_rx.h"
static const unsigned frequencies[]={150,300,450,600,750,1050,1350,1500,1650,1950,2100,2250,2550,2700,2850,3000,3150,3300,3450,3600,3750,900,1200,1800,2400};
static unsigned seed=12543;
static unsigned rnd(void){seed=seed*1664525u+1013904223u;return seed;}
static probe_result_t synth(unsigned trial,unsigned fault){
    probe_rx_t r;probe_result_t p;probe_rx_init(&r);
    double phi[25];for(unsigned j=0;j<25;j++)phi[j]=(rnd()%1000)*.00628318530718;
    double amp=3+(trial%5);
    for(unsigned i=0;i<5*PROBE_BLOCK;i++){
        double x=0;
        for(unsigned j=0;j<25;j++){
            if(fault==1)continue; /* missing signal */
            if(fault==2&&j>0)continue; /* single carrier */
            if(fault==3&&j<21)continue; /* wideband noise only */
            if(fault==4&&j>=10)continue; /* half band missing */
            if(fault==5&&j==trial%21)continue; /* one required carrier missing */
            if(j>=21&&fault!=6)continue; /* normal notches */
            x+=amp*(.8+.4*(j%3)/2)*cos(6.28318530718*frequencies[j]*(i+trial)/8192+phi[j]);
        }
        if(fault==3)x=(int)(rnd()%65)-32;
        else if(fault!=1)x+=((int)(rnd()%3)-1);
        assert(x<128&&x>=-128);
        probe_rx_push(&r,(int)lrint(x));
    }
    probe_rx_result(&r,&p);return p;
}
static int expand(unsigned u){unsigned c=u^255,mag=(((c&15)*8+132)<<((c>>4)&7))-132;int v=(mag+128)>>8;return c&128?-v:v;}
static void native(void){
    static uint8_t data[72000];
    const char *modes[]={"v34","v90","v92"};
    for(unsigned m=0;m<3;m++)for(unsigned lane=0;lane<2;lane++){
        char path[128];snprintf(path,sizeof path,"reference/%s-%s.ulaw",modes[m],lane?"answerer":"caller");
        FILE *f=fopen(path,"rb");assert(f);assert(fread(data,1,sizeof data,f)==sizeof data);fclose(f);
        #define WINDOWS ((72000*128/125-820)/164+1)
        static unsigned valid[WINDOWS],energy[WINDOWS];
        unsigned hits=0,peak=0,peak_at=0;
        for(unsigned j=0;j<WINDOWS;j++){
            unsigned t=j*164;probe_rx_t r;probe_result_t p;probe_rx_init(&r);
            for(unsigned i=0;i<820;i++)probe_rx_push(&r,expand(data[(t+i)*125/128]));
            probe_rx_result(&r,&p);valid[j]=p.valid;energy[j]=p.signal;
            if(p.valid){assert(t>3*8192 && t<7*8192);hits++;if(p.signal>peak){peak=p.signal;peak_at=j;}}
        }
        unsigned high=0,low=0,low_sum=0,high_sum=0;
        for(unsigned j=0;j<WINDOWS;j++)if(valid[j]){
            if(energy[j]*4>peak*3){high++;high_sum+=energy[j];}
            if(j>peak_at&&energy[j]*6>peak&&energy[j]*3<peak){low++;low_sum+=energy[j];}
        }
        assert(high>=3&&low>=5);
        double ratio=(double)high_sum/high/(low_sum/(double)low);
        assert(ratio>3&&ratio<5);
        printf("Native %s lane %u: %u L1 and %u L2 spectra, ratio %.3f, %u accepted windows\n",modes[m],lane,high,low,ratio,hits);
    }
}
int main(void){
    for(unsigned i=0;i<40;i++){
        probe_result_t p=synth(i,0);assert(p.valid);
        for(unsigned bad=1;bad<=6;bad++){
            p=synth(i,bad);
            if(p.valid){fprintf(stderr,"false probe trial %u fault %u signal %u notch %u min %u max %u\n",i,bad,p.signal,p.notches,p.min,p.max);return 1;}
        }
    }
    puts("40 independent combs, 240 negative controls PASS");
    native();
}
