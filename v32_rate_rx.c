/* Nominal 8 kHz, 1800 Hz V.32bis four-point differential rate receiver.
 * Timing hypotheses are selected from received samples, not TX timing.
 * Self-synchronizing descrambler learns state from differential decisions.
 * No adaptive equalization, frequency tracking or 128-QAM data decoding. */
#include "v32_rate_rx.h"

#define RATES 0x1660u
#define SET_SYNC 0x8880u
#define E_SYNC 0x888fu
#define SYNC_MASK 0x888fu
static const int16_t sin40[40]={0,126,40,-114,-75,91,104,-58,-122,20,128,20,-122,-58,104,91,-75,-114,40,126,0,-126,-40,114,75,-91,-104,58,122,-20,-128,-20,122,58,-104,-91,75,114,-40,-126};
static void phase_reset(v32_rate_phase_t *p){
    p->i=p->q=0;p->scrambler=p->shift=p->bits=p->r_end=0;
    p->previous=p->r_word=0;
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void v32_rate_rx_init(v32_rate_rx_t *s,unsigned sending_role,unsigned lab_e){
    for(unsigned i=0;i<26;i++)s->i[i]=s->q[i]=0;
    s->pos=s->clock=s->silence=s->carrier=s->locked=0;
    s->role=sending_role;s->lab_e=lab_e;
    for(unsigned j=0;j<10;j++)s->metric[j]=0;
    s->acquire_count=s->offset=0;phase_reset(&s->candidate);
    s->event=s->word=s->last_r=s->last_e=s->r_count=s->e_count=0;
}
static unsigned one_rate(unsigned w){unsigned r=w&RATES;return r&&!(r&(r-1));}
static inline __attribute__((always_inline)) void raw_bit(v32_rate_rx_t *s,v32_rate_phase_t *p,unsigned bit){
    unsigned raw=(bit^(p->scrambler>>(s->role?4:17))^(p->scrambler>>22))&1;
    p->scrambler=((p->scrambler<<1)|bit)&0x7fffff;
    p->shift=(p->shift>>1)|(raw<<31);p->bits++;
    unsigned w=p->shift>>16;
    if(p->bits>=55&&w==(p->shift&65535)){
        if((w&SYNC_MASK)==SET_SYNC&&(w&RATES)){
            p->r_word=w;p->r_end=p->bits;
            if(!s->last_r){s->event=V32_RATE_R;s->word=s->last_r=w;s->r_count++;}
        }else if(s->lab_e&&(w&SYNC_MASK)==E_SYNC&&one_rate(w)&&!s->last_e){
            /* Distinct format-only qualification for the repeated E lab
             * signal. It does not authorize a normal-call transition. */
            s->event=V32_RATE_E;s->word=s->last_e=w;s->e_count++;
        }
    }
    if(!s->lab_e&&p->r_word&&p->r_word==s->last_r&&p->bits-p->r_end==16&&
       (w&SYNC_MASK)==E_SYNC&&one_rate(w)&&(w&RATES&p->r_word)&&!s->last_e){
        s->event=V32_RATE_E;s->word=s->last_e=w;s->e_count++;
    }
}
static void decision(v32_rate_rx_t *s,v32_rate_phase_t *p,int32_t i,int32_t q){
    if((i<0?-i:i)+(q<0?-q:q)<12){phase_reset(p);return;}
    if(p->previous){
        int32_t dot=p->i*i+p->q*q,cross=p->i*q-p->q*i;
        unsigned pair;
        if((dot<0?-dot:dot)>=(cross<0?-cross:cross))pair=dot>=0?2:1;
        else pair=cross>0?0:3;
        raw_bit(s,p,pair&1);raw_bit(s,p,pair>>1);
    }
    p->i=i;p->q=q;p->previous=1;
}
static inline int32_t filter(const int16_t *x){
    return (1094*x[6]+912*(x[5]+x[7])+478*(x[4]+x[8])+
            40*(x[3]+x[9])-191*(x[2]+x[10])-174*(x[1]+x[11])-
            31*(x[0]+x[12]))>>10;
}
void v32_rate_rx_push(v32_rate_rx_t *s,int8_t sample){
    s->event=V32_RATE_NONE;
    if(s->last_e)return;
    if(!sample){
        if(s->silence>=80)return;
        if(s->silence<80&&++s->silence==80){
            for(unsigned j=0;j<10;j++)s->metric[j]=0;
    s->acquire_count=s->offset=0;phase_reset(&s->candidate);
            s->last_r=0;s->locked=0;
        }
    }else s->silence=0;
    unsigned phase=s->carrier;if(++s->carrier==40)s->carrier=0;
    unsigned cosine=phase+10;if(cosine>=40)cosine-=40;
    /* 40-sample nominal carrier; cosine is phase + one quarter-period. */
    int16_t i=(int16_t)((sample*(int32_t)sin40[cosine])>>4);
    int16_t q=(int16_t)((-sample*(int32_t)sin40[phase])>>4);
    unsigned p=s->pos;
    s->i[p]=s->i[p+13]=i;s->q[p]=s->q[p+13]=q;
    if(++p==13)p=0;s->pos=p;
    unsigned clock=s->clock;
    s->clock=clock+3>=10?clock-7:clock+3;
    if(s->silence>=80)return;
    /* Acquire symbol timing from the received matched-filter magnitude.
     * Wait for filter fill, then average three symbols per 10 samples
     * across every fractional clock possibility. Only the selected
     * symbol clock is filtered after acquisition. */
    if(s->locked){
        unsigned slot=clock+s->offset;if(slot>=10)slot-=10;
        if(slot>=3)return;
        decision(s,&s->candidate,filter(s->i+p),filter(s->q+p));
    }else{
        if(s->acquire_count<20){s->acquire_count++;return;}
        int32_t re=filter(s->i+p),im=filter(s->q+p);
        unsigned energy=(unsigned)(re*re+im*im)>>4;
        unsigned first=clock?10-clock:0;
        s->metric[first]+=energy;
        if(++first==10)first=0;s->metric[first]+=energy;
        if(++first==10)first=0;s->metric[first]+=energy;
        if(++s->acquire_count==260){
            unsigned best=0;for(unsigned j=1;j<10;j++)if(s->metric[j]>s->metric[best])best=j;
            s->offset=best;s->locked=1;phase_reset(&s->candidate);
        }
    }
}
