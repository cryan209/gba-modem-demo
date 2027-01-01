#include "compare_audio.h"
#include "reference_calls.h"
#define SINE256_LINKAGE
#include "sine256.h"

const ref_call_t *compare_reference(unsigned mode){return &reference_calls[mode];}
void compare_start(compare_t *s,unsigned mode){
    s->mode=mode;s->stage=REF_DIAL;s->t=s->index=s->fraction=s->source_count=0;
    s->crc=s->source_crc=2166136261u;
    info_monitor_init(&s->info,mode);
}
static int8_t expand(uint8_t u){
    unsigned c=(unsigned)(~u)&255;
    unsigned mag=(((c&15)*8+132)<<((c>>4)&7))-132;
    /* symmetric rounding at the GBA's signed 8-bit output resolution */
    int v=(mag+128)>>8;
    return (int8_t)((c&128)?-v:v);
}
static int8_t oscillator(uint32_t t,unsigned f,unsigned g){
    return (int8_t)((sine256[((t*f)>>5)&255]+sine256[((t*g)>>5)&255])>>9);
}
static int8_t dial(uint32_t t){
    /* 500 ms dial tone, 4 DTMF digits, then a quiet guard period. */
    if(t<4096)return oscillator(t,350,440);
    t-=4096;
    /* Digits 2900, 128 ms on, 64 ms off. */
    unsigned d=0;
    while(t>=1536&&d<4){t-=1536;d++;}
    static const unsigned low[]={697,852,941,941},high[]={1336,1477,1336,1336};
    return d<4&&t<1024?oscillator(t,low[d],high[d]):0;
}
void compare_next(compare_t *s,int8_t *a,int8_t *b){
    *a=*b=0;
    if(s->stage==REF_READY||s->stage==REF_END)return;
    const ref_call_t *c=compare_reference(s->mode);
    if(s->t<REF_PREFIX){*a=dial(s->t);}
    else if(s->index<c->count){
        s->stage=s->index<c->connect?REF_TRAIN:s->index<c->ath?REF_DATA:REF_RELEASE;
        uint8_t x=c->caller[s->index],y=c->answerer[s->index];
        *a=expand(x);*b=expand(y);
        /* Exact 8000:8192 clock ratio = 125:128. No skipped source samples. */
        s->fraction+=125;
        if(s->fraction>=128){
            s->fraction-=128;
            info_monitor_push(&s->info,*a,*b,s->index);
            s->index++;
            s->source_crc=(s->source_crc^x)*16777619u;
            s->source_crc=(s->source_crc^y)*16777619u;s->source_count++;
        }
    }else{s->stage=REF_END;return;}
    s->crc=(s->crc^(uint8_t)*a)*16777619u;
    s->crc=(s->crc^(uint8_t)*b)*16777619u;s->t++;
}
