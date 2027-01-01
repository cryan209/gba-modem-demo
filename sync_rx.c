#include "sync_rx.h"
extern const int16_t sine256[256];
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define COLD
#endif
COLD void sync_rx_init(sync_rx_t *r,unsigned digital,unsigned s_samples,unsigned bar_samples)
{
    r->cut=s_samples;r->end=s_samples>=128&&bar_samples>=24?s_samples+bar_samples:0;
    r->t=r->s=r->bar=r->ref_energy=0;r->digital=digital;
    r->step[0]=digital?699050667u:958698057u;
    r->step[1]=digital?2097152000u:1797558857u;
    for(unsigned n=0;n<2;n++)r->phase[n]=r->i[n]=r->q[n]=r->ref_i[n]=r->ref_q[n]=0;
}
static int power(int i,int q){return i*i+q*q;}
static unsigned comparable(int a,int b){return b*4>a&&b<a*4;}
static unsigned reversed(int ai,int aq,int bi,int bq)
{
    int pa=power(ai,aq),pb=power(bi,bq),dot=ai*bi+aq*bq;
    return comparable(pa,pb)&&dot<0&&(-dot)*4>pa+pb;
}
void sync_rx_push(sync_rx_t *r,int sample)
{
    if(r->t>=r->end)return;
    unsigned t=r->t++;
    unsigned ref=t>=r->cut-128&&t<r->cut-16;
    unsigned bar=t>=r->end-(r->digital?24u:16u);
    if(ref)r->ref_energy+=(unsigned)(sample*sample);
    for(unsigned n=0;n<2;n++){
        unsigned p=r->phase[n]>>24;r->phase[n]+=r->step[n];
        if(ref||bar){
            r->i[n]+=sample*(sine256[(p+64)&255]>>8);
            r->q[n]+=sample*(sine256[p]>>8);
        }
    }
    if(t+1==r->cut-16){
        for(unsigned n=0;n<2;n++){
            r->ref_i[n]=r->i[n]>>7;r->ref_q[n]=r->q[n]>>7;
            r->i[n]=r->q[n]=0;
        }
        int a=power(r->ref_i[0],r->ref_q[0]),b=power(r->ref_i[1],r->ref_q[1]);
        /* A strong fundamental plus alternating-pattern energy.
         * Not just a carrier/energy detector. */
        r->s=a>10000&&b>4000&&b*16>a&&b<a*4&&(unsigned)(a+b)>4*r->ref_energy;
    }
    if(t+1==r->end&&r->s){
        unsigned shift=r->digital?5:4;
        int i0=r->i[0]>>shift,q0=r->q[0]>>shift,i1=r->i[1]>>shift,q1=r->q[1]>>shift;
        unsigned harmonic=r->digital?
            (power(i1,q1)*16>power(r->ref_i[1],r->ref_q[1]) && power(i1,q1)<8*power(r->ref_i[1],r->ref_q[1]) && power(i1,q1)*32>power(i0,q0)):
            reversed(r->ref_i[1],r->ref_q[1],i1,q1);
        /* Sd's nominal six-DS0 pattern is resampled to the GBA clock;
         * a fractional clock reset rotates the near-Nyquist harmonic.
         * Require harmonic energy but use its fundamental for inversion. */
        r->bar=reversed(r->ref_i[0],r->ref_q[0],i0,q0)&&harmonic;
    }
}
