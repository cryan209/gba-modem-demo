#include "dil_rx.h"
#if defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#pragma clang section rodata=".romsymbols"
#endif
#include "protocol_fixture.h"
#include "dil_rx_tables.h"
#include "dil_profiles.h"
#if GBA_PROFILE != 4
#error DIL receiver currently requires the zero-reference measurement descriptor
#endif
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define COLD
#endif
COLD void dil_rx_init(dil_rx_t *r)
{
    r->clock=8192;r->segment=r->pos=r->symbols=0;
    r->lo=0;r->hi=127;
    r->good=r->bad=r->exact=r->ambiguous=0;r->range_crc=2166136261u;
}
/* The coefficient is based solely on the locally requested descriptor,
 * not TX PCM or its codeword indices. Reference is zero in this profile.
 * Discard the first two observations of each segment: those contain
 * an unknown previous magnitude. Do not invent a code for ambiguous bins. */
#ifdef GBA_NEGOTIATE
__attribute__((noinline)) static void dil_alt(dil_rx_t *r,int8_t sample)
{
    const dil_profile_t *p=&dil_profiles[dil_selection];
    unsigned t=p->train[r->segment],ch=t>>4;
    if(r->pos>=2){
        unsigned interval=dil_bounds[p->coef[p->offset[ch]+r->pos]][sample+128];
        unsigned lo=interval&255,hi=interval>>8;
        if(lo>r->lo)r->lo=lo;
        if(hi<r->hi)r->hi=hi;
    }
    r->symbols++;
    if(++r->pos==(p->h[ch]+1u)*6u){
        if(r->lo<=t&&t<=r->hi){r->good++;if(r->lo==r->hi)r->exact++;else r->ambiguous++;}
        else r->bad++;
        r->range_crc=(r->range_crc^(r->lo|(r->hi<<8)))*16777619u;
        r->lo=0;r->hi=127;r->pos=0;
        if(++r->segment==p->train_n)r->segment=0;
    }
}
#endif
void dil_rx_push(dil_rx_t *r,int8_t sample)
{
    if(r->clock>=8192){
        r->clock-=8192;
#ifdef GBA_NEGOTIATE
        if(dil_selection!=4){dil_alt(r,sample);r->clock+=8000;return;}
#endif
        if(r->pos>=2){
            unsigned interval=bounds[row_index[r->pos]][sample+128];
            unsigned lo=interval&255,hi=interval>>8;
            if(lo>r->lo)r->lo=lo;
            if(hi<r->hi)r->hi=hi;
        }
        r->symbols++;
        if(++r->pos==sizeof row_index){
            unsigned train=DIL_TRAIN[r->segment];
            if(r->lo<=train&&train<=r->hi){
                r->good++;
                if(r->lo==r->hi)r->exact++;else r->ambiguous++;
            }else r->bad++;
            r->range_crc=(r->range_crc^(r->lo|(r->hi<<8)))*16777619u;
            r->lo=0;r->hi=127;r->pos=0;
            if(++r->segment==DIL_TRAIN_N)r->segment=0;
        }
    }
    r->clock+=8000;
}
