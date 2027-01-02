#include "probe_rx.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define COLD
#endif
/* Q12 two-cos coefficient, 8192 Hz internal line. */
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
#define PROBE_TABLE __attribute__((section(".ewram_init")))
#else
#define PROBE_TABLE
#endif
static const int16_t coeff[PROBE_BINS] PROBE_TABLE={
    8138,7976,7709,7340,6874,5676,4179,3343,2462,615,-327,-1264,-3077,-3928,-4727,-5464,-6129,-6712,-7207,-7606,-7905,6317,4960,1549,-2185
};
COLD void probe_rx_init(probe_rx_t *r)
{
    r->group=r->pos=r->done=0;
    for(unsigned n=0;n<5;n++)r->a[n]=r->b[n]=0;
}
COLD void probe_rx_push(probe_rx_t *r,int sample)
{
    if(r->done)return;
    unsigned offset=r->group*5;
    for(unsigned n=0;n<5;n++){
        int s=sample+((coeff[offset+n]*r->a[n])>>12)-r->b[n];
        r->b[n]=r->a[n];r->a[n]=s;
    }
    if(++r->pos!=PROBE_BLOCK)return;
    for(unsigned n=0;n<5;n++){
        /* scaled before squaring, even full-scale single-tone input
         * fits signed 32-bit. Negative rounding residue is zeroed. */
        int a=r->a[n]>>3,b=r->b[n]>>3;
        int power=a*a+b*b-(((coeff[offset+n]*a)>>12)*b);
        r->energy[offset+n]=power>0?(unsigned)power:0;
        r->a[n]=r->b[n]=0;
    }
    r->pos=0;
    if(++r->group==5)r->done=1;
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void probe_rx_result(const probe_rx_t *r,probe_result_t *out)
{
    out->signal=out->notches=out->max=out->valid=0;out->min=UINT32_MAX;
    if(!r->done)return;
    for(unsigned n=0;n<21;n++){
        unsigned x=r->energy[n];out->signal+=x;
        if(x<out->min)out->min=x;
        if(x>out->max)out->max=x;
    }
    for(unsigned n=21;n<25;n++)out->notches+=r->energy[n];
    /* Ensure a broad comb, not dial tone, silence or wideband noise.
     * Minimum carrier > 1/8 mean, maximum < 4x mean, mean notch
     * < 1/5 mean carrier. Thresholds are local qualification, not
     * a claim of ITU receiver sensitivity or channel estimation. */
    out->valid=out->signal>21*90 &&
        out->min*168u>out->signal && out->max*21u<out->signal*4u &&
        out->notches*105u<out->signal*4u;
}
