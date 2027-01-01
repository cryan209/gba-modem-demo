/* Live V.32bis transmitter. AUTO retains the native clause 6 trace.
 * HOLD uses internal V.21, A/C and S receive detectors to gate acquisition
 * and data entry. Remaining TRN/R/E sequence is scheduled. No PCM
 * recordings, external line input, or data receiver. */
#include "v32_live.h"
#include "v32_fixture.h"
#include "sine256.h"
#define FNV 2166136261u
#define STEP8(hz) ((uint32_t)(((uint64_t)(hz)*4294967296ULL+4000)/8000))
#define START_CALL 33597u
#define START_ANS 32957u
#define V8_ANSWER_END 32480u
#define SOURCE_END 101800u
enum { A,C,AC,CA,Z,S,COND,R,R3,E };
typedef struct { uint16_t n;uint8_t kind; } event_t;
static const event_t caller[]={{160,A},{80,C},{3745,Z},{64,S},{3600,COND},{1712,R},{8,E}};
static const event_t answer[]={{288,AC},{128,CA},{64,AC},{16,Z},{3600,COND},{184,R},{3641,Z},{1552,COND},{128,R3},{8,E}};
static const uint8_t diff4[4][4]={{2,3,0,1},{0,2,1,3},{3,1,2,0},{1,0,3,2}};
static const uint8_t trellis[8][4]={{0,2,3,1},{4,7,5,6},{1,3,2,0},{7,4,6,5},{2,0,1,3},{6,5,7,4},{3,1,0,2},{5,6,4,7}};
static unsigned scramble(v32_lane_t *s,unsigned b){
    b=(b^(s->reg>>(s->role?4:17))^(s->reg>>22))&1;
    s->reg=((s->reg<<1)|b)&0x7fffff;return b;
}
void v32_lane_start(v32_lane_t *s,unsigned role){
    s->reg=0;/* Native capture has a three-sample shaper/clock origin offset. */
    s->phase=0x53333333u; /* 117 degrees; arbitrary absolute carrier phase */
    s->train_crc=s->data_crc=FNV;
    s->role=role;s->ev=s->pos=s->train_count=s->data_count=s->diff=s->conv=s->baud=0;
    s->stream=s->pattern=s->acq_gate=s->acquired=s->sync_seen=0;s->prbs=0x7fff;
    for(unsigned i=0;i<9;i++)s->i[i]=s->q[i]=0;
}
unsigned v32_lane_symbol(v32_lane_t *s,int *re,int *im){
    const event_t *events=s->role?answer:caller;
    unsigned n=s->role?sizeof answer/sizeof*answer:sizeof caller/sizeof*caller;
    unsigned k=255;const int8_t *map=v32_map_4800;
    if(s->ev<n){
        event_t e=events[s->ev];unsigned p=s->pos;
        switch(e.kind){
        case A:k=0;break;case C:k=3;break;case AC:k=p&1?3:0;break;case CA:k=p&1?0:3;break;
        case S:k=p&1?2:0;break;
        case COND:
            if(p<256)k=p&1?2:0;
            else if(p<272)k=p&1?1:3;
            else{
                if(p==272)s->reg=0;
                unsigned b0=scramble(s,1),b1=scramble(s,1);
                k=p<528?(b0?3:0):b0|(b1<<1);s->diff=k;
            }break;
        case R:case R3:case E:{
            unsigned word=e.kind==R?0x9ff0:e.kind==R3?0x9990:0x999f;
            unsigned shift=(p&7)*2;
            unsigned b0=scramble(s,(word>>shift)&1),b1=scramble(s,(word>>(shift+1))&1);
            k=s->diff=diff4[s->diff][b0|(b1<<1)];
            break;}
        default:break;
        }
        s->train_crc=(s->train_crc^k)*16777619u;s->train_count++;
        if(++s->pos==e.n){
            s->pos=0;
            /* Repeat the answerer's final AC interval or the caller's
             * quiet interval until acquisition succeeds. AUTO and the
             * standalone mapper remain unchanged. */
            if(!(s->acq_gate&&s->ev==2&&!s->acquired))s->ev++;
        }
    }else if((!s->acq_gate||s->sync_seen)&&(s->stream||s->data_count<V32_DATA_SYMBOLS)){
        unsigned p=s->data_count,q=0;
        for(unsigned i=0;i<6;i++){
            unsigned b=1;
            if(p>=128){
                unsigned j=(p-128)*6+i;
                if(s->role||(s->stream&&s->pattern==V32_FLAGS))b=(0x7e>>(j&7))&1;
                else if(s->stream){
                    if(s->pattern==V32_ALT)b=j&1;
                    else {
                        b=(s->prbs>>14)&1;
                        s->prbs=((s->prbs<<1)|(((s->prbs>>14)^(s->prbs>>13))&1))&0x7fff;
                    }
                }else b=(v32_caller_bits[j>>3]>>(j&7))&1;
            }
            q|=scramble(s,b)<<i;
        }
        s->diff=(s->diff+(q&3))&3;s->conv=trellis[s->conv][s->diff];
        k=((q<<1)&0x78)|(s->diff<<1)|(s->conv>>2);
        map=v32_map_14400;s->data_count++;s->data_crc=(s->data_crc^k)*16777619u;
    }
    *re=k==255?0:map[k*2];*im=k==255?0:map[k*2+1];return k;
}
static int8_t clip(int32_t v){
    if(v>127)v=127;if(v< -127)v=-127;return (int8_t)v;
}
int8_t v32_lane_sample(v32_lane_t *s){
    /* Native V.17/32bis 8kHz bank: 2400 baud, ten fractional phases,
     * nine taps, continuous shaper/carrier across E -> B1. */
    if((s->baud+=3)>=10){
        s->baud-=10;int re,im;v32_lane_symbol(s,&re,&im);
        for(unsigned i=0;i<8;i++){s->i[i]=s->i[i+1];s->q[i]=s->q[i+1];}
        s->i[8]=re;s->q[8]=im;
    }
    const int16_t *c=v32_rrc+(9-s->baud)*9;
    int32_t i=0,q=0;
    for(unsigned j=0;j<9;j++){i+=s->i[j]*c[j];q+=s->q[j]*c[j];}
    unsigned p=s->phase>>24;s->phase+=STEP8(1800);
    int32_t mix=(i>>7)*sine256[(p+64)&255]-(q>>7)*sine256[p];
    /* -14 dBm0 native TX gain: ~4 signed speaker counts per I/Q unit. */
    return clip((mix+262144)>>19);
}
static int8_t dial(uint32_t t){
    unsigned f=350,g=440;
    if(t>=4096){
        unsigned d=(t-4096)/1536;
        if(d>=4||((t-4096)%1536)>=1024)return 0;
        static const uint16_t lo[]={697,852,941,941},hi[]={1336,1477,1336,1336};
        f=lo[d];g=hi[d];
    }
    return (int8_t)((sine256[((t*f)>>5)&255]+sine256[((t*g)>>5)&255])>>9);
}
static unsigned framed(unsigned bit,const uint8_t *bytes,unsigned n){
    /* Ten marks then asynchronous 8N1 bytes, bit indices are relative. */
    if(bit<10)return 1;
    bit-=10;if(bit>=n*10)return 1;
    unsigned slot=bit%10;if(!slot)return 0;if(slot==9)return 1;
    return (bytes[bit/10]>>(slot-1))&1;
}
static int8_t v8(v32_live_t *s,unsigned role,unsigned t){
    static const uint8_t ci[]={0x00,0xc1},menu[]={0xe0,0xc1,0x05,0x13,0x10,0x2a};
    unsigned bit=0,start=0,active=0;
    if(!role){
        if(t>=7840&&t<11040){start=7840;bit=framed(((t-start)*3/80)%30,ci,2);active=1;}
        else if(t>=20160&&t<31360){start=20160;bit=framed(((t-start)*3/80)%70,menu,6);active=1;}
        else if(t>=31360&&t<32160){unsigned b=(t-31360)*3/80;start=20160;bit=b%10==9;active=1;}
    }else{
        if(t>=7680&&t<24480){
            uint32_t dt=t-7680;
            unsigned p=(dt*STEP8(2100)+(dt/3600%2?0x80000000u:0))>>24;
            int32_t am=(sine256[(dt*STEP8(15))>>24]>>3)+16384;
            return clip((sine256[p]*am)>>23);
        }
        if(t>=25080&&t<V8_ANSWER_END){start=25080;bit=framed(((t-start)*3/80)%70,menu,6);active=1;}
    }
    if(!active){s->v8phase[role]=0;return 0;}
    unsigned ix=s->v8phase[role]>>24;
    s->v8phase[role]+=role?(bit?STEP8(1650):STEP8(1850)):(bit?STEP8(980):STEP8(1180));
    return (int8_t)(sine256[ix]>>9);
}
/* 80-sample coherent detector, independent of the transmitting DDS and
 * symbol counter. Constant A or C is centred at 1800 Hz; alternating
 * antipodal AC produces sidebands at 600 and 3000 Hz. */
void v32_acq_init(v32_acq_rx_t *s,unsigned alternating){
    s->phase0=s->phase1=s->phase2=s->energy=0;s->i0=s->q0=s->i1=s->q1=s->i2=s->q2=0;
    s->count=s->consecutive=s->detected=0;s->alternating=alternating;
}
void v32_acq_push(v32_acq_rx_t *s,int8_t x){
    if(s->detected)return;
    unsigned p=s->phase0>>24;
    s->phase0+=s->alternating?STEP8(600):STEP8(1800);
    s->i0+=x*(sine256[(p+64)&255]>>7);s->q0+=x*(sine256[p]>>7);
    if(s->alternating){
        p=s->phase1>>24;s->phase1+=STEP8(3000);
        s->i1+=x*(sine256[(p+64)&255]>>7);s->q1+=x*(sine256[p]>>7);
    }
    if(s->alternating==2){
        p=s->phase2>>24;s->phase2+=STEP8(1800);
        s->i2+=x*(sine256[(p+64)&255]>>7);s->q2+=x*(sine256[p]>>7);
    }
    s->energy+=x*x;
    if(++s->count==80){
        int i=s->i0>>7,q=s->q0>>7;
        unsigned p0=(unsigned)(i*i+q*q);
        i=s->i1>>7;q=s->q1>>7;unsigned p1=(unsigned)(i*i+q*q);
        i=s->i2>>7;q=s->q2>>7;unsigned p2=(unsigned)(i*i+q*q);
        unsigned e=s->energy;
        /* S alternates adjacent quadrants: both sidebands and carrier.
         * Reject AC (no centre energy) and A/C (no sidebands). */
        unsigned ok=e>1200&&(s->alternating==2?
            (p0>4*e&&p1>4*e&&p2>10*e&&p0+p1+p2>27*e):
            s->alternating?(p0>6*e&&p1>6*e&&p0+p1>24*e):p0>25*e);
        if(ok){if(++s->consecutive>=3)s->detected=1;}else s->consecutive=0;
        s->count=s->energy=0;s->i0=s->q0=s->i1=s->q1=s->i2=s->q2=0;
    }
}
#define NEVER UINT32_MAX
#define CI_START 7840u
#define HOLD_TIMEOUT 100000u
/* Complete the actual transmitted frame before changing modulation.
 * Frame duration in thirds of a sample (30 or 70 FSK bits). */
static uint32_t frame_end(uint32_t t,uint32_t start,unsigned thirds){
    unsigned n=(t-start)*3/thirds+1;
    return start+(n*thirds+2)/3;
}
static unsigned hold_phase(const v32_live_t *s,unsigned role,unsigned t){
    if(!role){
        if(t>=CI_START&&t<s->ci_end)return V32_CI;
        if(t>=s->cm_start&&t<s->cm_end)return V32_MENU;
        if(t>=s->cm_end&&t<s->cj_end)return V32_CJ;
    }else{
        if(t>=s->ans_start&&t<s->ans_end)return V32_CI;
        if(t>=s->jm_start&&t<s->jm_end)return V32_MENU;
    }
    return V32_IDLE;
}
static int8_t hold_v8(v32_live_t *s,unsigned role,unsigned t){
    static const uint8_t ci[]={0x00,0xc1},menu[]={0xe0,0xc1,0x05,0x13,0x10,0x2a};
    unsigned phase=hold_phase(s,role,t),bit;
    if(phase==V32_CI&&role){
        uint32_t dt=t-s->ans_start;
        unsigned p=(dt*STEP8(2100)+(dt/3600%2?0x80000000u:0))>>24;
        int32_t am=(sine256[(dt*STEP8(15))>>24]>>3)+16384;
        return clip((sine256[p]*am)>>23);
    }
    if(phase==V32_CI)bit=framed(((t-CI_START)*3/80)%30,ci,2);
    else if(phase==V32_MENU)bit=framed(((t-(role?s->jm_start:s->cm_start))*3/80)%70,menu,6);
    else if(phase==V32_CJ)bit=((t-s->cm_end)*3/80)%10==9;
    else{s->v8phase[role]=0;return 0;}
    unsigned ix=s->v8phase[role]>>24;
    s->v8phase[role]+=role?(bit?STEP8(1650):STEP8(1850)):(bit?STEP8(980):STEP8(1180));
    return (int8_t)(sine256[ix]>>9);
}
static void hold_receive(v32_live_t *s,unsigned t){
    int8_t x=s->mute&1?0:s->x,y=s->mute&2?0:s->y;
    if(!s->v8_result){
        v21_rx_push(&s->rx_low,x);v21_rx_push(&s->rx_high,y);
        if(s->cm_start==NEVER)answer_tone_push(&s->tone,y);
        if(s->ans_start==NEVER&&s->rx_low.ci&&s->rx_low.last_ci==0xc1)
            s->ans_start=t+160;
        if(s->cm_start==NEVER&&s->tone.detected){
            s->ci_end=frame_end(t,CI_START,2400);
            s->cm_start=t+15200;
            if(s->ci_end+240>s->cm_start)s->cm_start=s->ci_end+240;
        }
        if(s->jm_start==NEVER&&v21_v32bis_offer(&s->rx_low)){
            s->ans_end=t+1;s->jm_start=t+240;
        }
        if(s->cm_end==NEVER&&v21_v32bis_offer(&s->rx_high)){
            s->cm_end=frame_end(t,s->cm_start,5600);
            s->cj_end=s->cm_end+800;
        }
        if(s->cj_end!=NEVER&&s->rx_low.cj){
            s->jm_end=frame_end(t,s->jm_start,5600);
            if(s->jm_end<s->cj_end)s->jm_end=s->cj_end;
            s->training_start[1]=s->jm_end+477;s->v8_result=1;
        }
    }else if(!s->acq_result){
        if(t>=s->training_start[1]&&!s->ac[0].detected){
            v32_acq_push(&s->ac[0],y);
            if(s->ac[0].detected)s->training_start[0]=t+400;
        }
        if(t>=s->training_start[0]&&!s->ac[1].detected){
            v32_acq_push(&s->ac[1],x);
            if(s->ac[1].detected){s->lane[0].acquired=s->lane[1].acquired=1;s->acq_result=1;}
        }
    }else if(!s->sync_result){
        /* The two independent S detectors listen to the actual line samples.
         * Both must see synchronization before B1/data can begin. */
        if(!s->sync[0].detected)v32_acq_push(&s->sync[0],y);
        if(!s->sync[1].detected)v32_acq_push(&s->sync[1],x);
        if(s->sync[0].detected&&s->sync[1].detected){
            s->lane[0].sync_seen=s->lane[1].sync_seen=1;s->sync_result=1;
        }
    }
    if(t>=HOLD_TIMEOUT&&!s->sync_result){
        if(!s->v8_result)s->v8_result=2;
        else if(!s->acq_result)s->acq_result=2;
        else s->sync_result=2;
        s->stage=REF_END;
    }
}
void v32_live_start(v32_live_t *s,unsigned mode){
    s->mode=mode;s->stage=REF_DIAL;s->t=0;s->crc=FNV;s->source_crc=FNV;s->source_count=0;
    s->frac=128;s->source_time=0;s->v8phase[0]=s->v8phase[1]=0;s->x=s->y=0;
    v32_lane_start(&s->lane[0],0);v32_lane_start(&s->lane[1],1);
    s->lane[0].stream=s->lane[1].stream=!!mode;
    s->lane[0].acq_gate=s->lane[1].acq_gate=!!mode;
    s->v8_result=s->acq_result=s->sync_result=s->mute=0;
    s->ci_end=s->ans_start=s->ans_end=s->cm_start=s->cm_end=s->cj_end=s->jm_start=s->jm_end=NEVER;
    s->training_start[0]=s->training_start[1]=NEVER;
    v21_rx_init_profile(&s->rx_low,0,8000,6);v21_rx_init_profile(&s->rx_high,1,8000,6);
    answer_tone_init_rate(&s->tone,8000);v32_acq_init(&s->ac[0],1);v32_acq_init(&s->ac[1],0);
    v32_acq_init(&s->sync[0],2);v32_acq_init(&s->sync[1],2);
}
void v32_live_next(v32_live_t *s,int8_t *a,int8_t *b){
    *a=*b=0;if(s->stage==REF_READY||s->stage==REF_END)return;
    if(s->t<REF_PREFIX){*a=dial(s->t);}
    else {
        if(s->frac>=128){
            s->frac-=128;
            unsigned t=s->source_time++;
            if(!s->mode&&t>=SOURCE_END){s->stage=REF_END;return;}
            if(s->mode){
                s->x=t<s->training_start[0]?hold_v8(s,0,t):v32_lane_sample(&s->lane[0]);
                s->y=t<s->training_start[1]?hold_v8(s,1,t):v32_lane_sample(&s->lane[1]);
                if(!s->sync_result)hold_receive(s,t);
                if(s->stage==REF_END)return;
            }else{
                s->x=t<START_CALL?v8(s,0,t):v32_lane_sample(&s->lane[0]);
                s->y=t<START_ANS?v8(s,1,t):v32_lane_sample(&s->lane[1]);
            }
            s->source_count++;
            s->source_crc=(s->source_crc^(uint8_t)s->x)*16777619u;
            s->source_crc=(s->source_crc^(uint8_t)s->y)*16777619u;
            if(!s->mode&&s->lane[0].data_count==V32_DATA_SYMBOLS&&s->lane[1].data_count==V32_DATA_SYMBOLS)s->stage=REF_RELEASE;
            else if(s->lane[0].data_count>=128&&s->lane[1].data_count>=128)s->stage=REF_DATA;
            else s->stage=REF_TRAIN;
        }
        *a=s->x;*b=s->y;s->frac+=125;
    }
    s->crc=(s->crc^(uint8_t)*a)*16777619u;s->crc=(s->crc^(uint8_t)*b)*16777619u;s->t++;
}

void v32_live_set_pattern(v32_live_t *s,unsigned pattern){
    if(pattern<=V32_FLAGS)s->lane[0].pattern=pattern;
}
unsigned v32_live_phase(const v32_live_t *s,unsigned role){
    if(s->stage==REF_READY||s->stage==REF_END)return V32_IDLE;
    if(s->stage==REF_DIAL)return role?V32_IDLE:V32_DIAL;
    unsigned t=s->source_time;
    if(s->mode){
        if(t<s->training_start[role])return hold_phase(s,role,t);
    }else if(t<(role?START_ANS:START_CALL)){
        if(!role){
            if(t<7840)return V32_IDLE;
            if(t<20160)return t<11040?V32_CI:V32_IDLE;
            if(t<31360)return V32_MENU;
            if(t<32160)return V32_CJ;
        }else{
            if(t>=7680&&t<24480)return V32_CI;
            if(t>=25080&&t<V8_ANSWER_END)return V32_MENU;
        }
        return V32_IDLE;
    }
    const v32_lane_t *lane=&s->lane[role];
    const event_t *events=role?answer:caller;
    unsigned n=role?sizeof answer/sizeof*answer:sizeof caller/sizeof*caller;
    if(lane->ev<n){
        switch(events[lane->ev].kind){
        case A:case C:case AC:case CA:return V32_AC;
        case Z:return V32_IDLE;
        case S:return V32_SYNC;
        case COND:return lane->pos<272?V32_SYNC:V32_TRN;
        case R:case R3:case E:return V32_RATE;
        }
    }
    if(lane->acq_gate&&!lane->sync_seen)return V32_IDLE;
    if(lane->data_count<128)return V32_B1;
    if(lane->stream||lane->data_count<V32_DATA_SYMBOLS)return V32_DATA;
    return V32_IDLE;
}
