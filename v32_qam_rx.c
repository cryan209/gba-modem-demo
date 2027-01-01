/* Clean-line V.32bis 14.4k hard-decision receive path.
 * E supplies only recovered scrambler history and symbol clock. B1's
 * specified ones train complex gain and resolve the four rotations;
 * subsequent PCM supplies all payload decisions. No TX-state access. */
#include "v32_qam_rx.h"
#include "reverse6.h"
const uint8_t reverse6[64]={0,32,16,48,8,40,24,56,4,36,20,52,12,44,28,60,2,34,18,50,10,42,26,58,6,38,22,54,14,46,30,62,1,33,17,49,9,41,25,57,5,37,21,53,13,45,29,61,3,35,19,51,11,43,27,59,7,39,23,55,15,47,31,63};
#if defined(__arm__) && !defined(__APPLE__)
#define QAM_TABLE __attribute__((section(".romsymbols")))
#else
#define QAM_TABLE
#endif
#include "v32_qam_tables.h"
#define FNV 2166136261u
#define QAM_COLD __attribute__((noinline))
#if defined(__arm__) && !defined(__APPLE__)
#undef QAM_COLD
#define QAM_COLD __attribute__((section(".romtext"),noinline))
#endif
static const uint8_t next_conv[8][4]={{0,2,3,1},{4,7,5,6},{1,3,2,0},{7,4,6,5},{2,0,1,3},{6,5,7,4},{3,1,0,2},{5,6,4,7}};
QAM_COLD void v32_qam_rx_init(v32_qam_rx_t *s,unsigned role,unsigned slot,uint32_t scrambler){
    s->pos=s->age=s->symbol=0;s->role=role;s->slot=(slot+9)%10;s->state=QAM_TRAIN;
    s->scrambler=scrambler;s->best=s->diff=s->conv=s->b1_good=s->errors=0;
    s->best_score=s->pending_gain=0;s->best_energy=1;s->bias=1;
    for(unsigned j=0;j<3;j++)s->timing_error[j]=s->timing_count[j]=0;s->inverse_i=s->inverse_q=0;s->byte=s->nbits=s->bytes=s->last_byte=s->event=s->trace_count=0;s->crc=FNV;s->until_trace=3600;
    for(unsigned j=0;j<4;j++){s->fit[j].real=s->fit[j].imag=0;s->fit[j].energy=0;s->fit[j].diff=j;s->fit[j].conv=0;}
}
static inline unsigned scramble_ones(v32_qam_rx_t *s){
    unsigned reg=s->scrambler;
    unsigned q=63^reverse6[(reg>>17)&63]^(s->role?reverse6[(reg<<1)&63]:reverse6[(reg>>12)&63]);
    if(s->role)q^=(q&1)<<5;
    s->scrambler=((reg<<6)|reverse6[q])&0x7fffff;return q;
}
static inline unsigned map(v32_qam_fit_t *f,unsigned q){
    f->diff=(f->diff+(q&3))&3;f->conv=next_conv[f->conv][f->diff];
    return ((q<<1)&0x78)|(f->diff<<1)|(f->conv>>2);
}
/* Bounded signed rounded division; avoids a soft runtime division helper
 * on ARM7. Only used for the B1 calibration, never per payload symbol. */
__attribute__((noinline)) static int32_t divround(int32_t num,uint32_t den){
    if(!den)return 0;
    unsigned neg=num<0,n=neg?(unsigned)-num:(unsigned)num,q=0;
    n+=den/2;
    uint32_t d=den,bit=1;
    while(d<=n/2){d<<=1;bit<<=1;}
    do{if(n>=d){n-=d;q|=bit;}d>>=1;bit>>=1;}while(bit);
    return neg?-(int32_t)q:(int32_t)q;
}
/* One correlation/division step per symbol, rather than a long
 * calibration burst that would starve the audio FIFO. */
__attribute__((noinline)) static void gain_step(v32_qam_rx_t *s,unsigned idx){
    if(idx<44){
        unsigned j=idx-40;
        v32_qam_fit_t *f=&s->fit[j];
        int32_t re=f->real>>8,im=f->imag>>8;
        uint32_t score=re*re+im*im;
        if(f->energy&&(uint64_t)score*s->best_energy>(uint64_t)s->best_score*f->energy){s->best=j;s->best_score=score;s->best_energy=f->energy;}
        return;
    }
    if(idx==96){
        unsigned best=1;
        for(unsigned j=0;j<3;j++)if(s->timing_count[j]&&s->timing_error[j]*s->timing_count[best]<s->timing_error[best]*s->timing_count[j])best=j;
        s->bias=best;return;
    }
    v32_qam_fit_t *f=&s->fit[idx<48?s->best:s->bias];
    if(idx==44||idx==100)s->gain_i=divround(f->real*16,f->energy);
    else if(idx==45||idx==101)s->gain_q=divround(f->imag*16,f->energy);
    else if(idx==46||idx==47||idx==102||idx==103){
        int32_t re=s->gain_i,im=s->gain_q;uint32_t n=re*re+im*im;
        if(n<16){s->state=QAM_FAIL;s->errors++;return;}
        if(idx==46||idx==102)s->inverse_i=divround(re*65536,n);
        else {
            s->inverse_q=divround(-im*65536,n);
            if(idx==47){
                s->diff=f->diff;s->conv=f->conv;
                for(unsigned j=0;j<3;j++){s->fit[j].real=s->fit[j].imag=0;s->fit[j].energy=0;}
            }
        }
    }
}
/* Pack two signed sums into one multiply/accumulate. The generated
 * coefficients bound either sum below 32768 for every signed byte input;
 * subtracting the signed lower half recovers the upper half exactly. */
__attribute__((noinline)) static uint32_t fir(const int8_t *x,const uint32_t *c){
    uint32_t a=0;
    #pragma clang loop unroll_count(3)
    for(unsigned k=0;k<27;k++)a+=(uint32_t)(int32_t)x[k]*c[k];
    return a;
}
static inline unsigned slice(v32_qam_rx_t *s,int32_t re,int32_t im){
    int32_t i=re*s->inverse_i-im*s->inverse_q,q=im*s->inverse_i+re*s->inverse_q;
    int32_t x=(i+2048)>>12,y=(q+2048)>>12;
    if(x< -9||x>9||y< -9||y>9)return 255;
    return qam_slice[y+9][x+9];
}
static inline void fail(v32_qam_rx_t *s){s->errors++;s->state=QAM_FAIL;}
static inline void decode(v32_qam_rx_t *s,unsigned k){
    unsigned d=(k>>1)&3,c=next_conv[s->conv][d];
    if((c>>2)!=(k&1)){fail(s);return;}
    unsigned q=((k>>1)&0x3c)|((d-s->diff)&3),reg=s->scrambler;
    s->diff=d;s->conv=c;
    unsigned raw=q^reverse6[(reg>>17)&63]^(s->role?reverse6[(reg<<1)&63]:reverse6[(reg>>12)&63]);
    if(s->role)raw^=(q&1)<<5;
    s->scrambler=((reg<<6)|reverse6[q])&0x7fffff;
    s->byte|=raw<<s->nbits;s->nbits+=6;
    if(s->nbits>=8){
        unsigned v=s->byte&255;s->last_byte=v;s->bytes++;s->crc=(s->crc^v)*16777619u;
        if(s->trace_count<6){s->trace[s->trace_count++]=v;if(s->trace_count==6)s->event=1;}
        if(!--s->until_trace){s->trace_count=0;s->until_trace=3600;}
        s->byte>>=8;s->nbits-=8;
    }

}
__attribute__((noinline)) static void train(v32_qam_rx_t *s,unsigned idx,int32_t re,int32_t im){
    if(idx<48){
        unsigned q=scramble_ones(s);
        for(unsigned j=0;j<4;j++){
            v32_qam_fit_t *f=&s->fit[j];unsigned k=map(f,q);
            if(s->age<27||idx>=40||((idx^j)&1))continue;
            int32_t x=qam_map[k*2],y=qam_map[k*2+1];
            f->real+=re*x+im*y;f->imag+=im*x-re*y;f->energy+=x*x+y*y;
        }
        if(idx>=40)s->pending_gain=idx;
    }else if(idx<128){
        unsigned q=scramble_ones(s);
        s->diff=(s->diff+(q&3))&3;s->conv=next_conv[s->conv][s->diff];
        unsigned k=((q<<1)&0x78)|(s->diff<<1)|(s->conv>>2);
        if(idx<96&&(idx&3)<3){
            unsigned j=idx&3;v32_qam_fit_t *f=&s->fit[j];
            int32_t x=qam_map[k*2],y=qam_map[k*2+1];
            f->real+=re*x+im*y;f->imag+=im*x-re*y;f->energy+=x*x+y*y;
            int32_t er=((re*s->inverse_i-im*s->inverse_q)>>7)-x*32;
            int32_t ei=((im*s->inverse_i+re*s->inverse_q)>>7)-y*32;
            if(er>1024)er=1024;if(er< -1024)er=-1024;
            if(ei>1024)ei=1024;if(ei< -1024)ei=-1024;
            s->timing_error[j]+=er*er+ei*ei;s->timing_count[j]++;
        }else if(idx>=96&&idx<=103)s->pending_gain=idx;
        else if(idx>=104&&!(idx&1)){
            unsigned got=slice(s,re,im);if(k!=got){fail(s);return;}s->b1_good++;
        }
        if(idx==127)s->state=QAM_DATA;
    }
}
__attribute__((noinline)) static void qam_symbol(v32_qam_rx_t *s,unsigned idx,unsigned p,unsigned slot){
    int32_t re=0,im=0;
    if(s->age>=27&&(idx<40||idx>=128||(idx>=48&&idx<96&&(idx&3)<3)||(idx>=104&&!(idx&1)))){
        uint32_t a0=fir(s->pcm+p,qam_fir[idx>=48&&idx<96?(idx&3):s->bias][slot]);
        int32_t low=(int16_t)a0;re=(int32_t)(a0-(uint32_t)low)>>20;im=low>>4;
        int32_t a=re,b=im;
        switch(idx&3){case 1:re=-b;im=a;break;case 2:re=-a;im=-b;break;case 3:re=b;im=-a;break;default:break;}
    }
    if(idx<128){train(s,idx,re,im);
    }else{
        unsigned k=slice(s,re,im);if(k==255){fail(s);return;}
        decode(s,k);
    }
}
void v32_qam_rx_push(v32_qam_rx_t *s,int8_t sample){
    s->event=0;if(s->state==QAM_IDLE||s->state==QAM_FAIL)return;
    unsigned slot=s->slot,p=s->pos;
    s->pcm[p]=s->pcm[p+27]=sample;
    if(++p==27)p=0;s->pos=p;s->slot=slot+3>=10?slot-7:slot+3;
    if(++s->age<=7)return;
    if(slot>=3){if(s->pending_gain){gain_step(s,s->pending_gain);s->pending_gain=0;}return;}
    qam_symbol(s,s->symbol++,p,slot);
}
