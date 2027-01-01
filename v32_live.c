/* Live V.32bis transmitter. AUTO retains the native clause 6 trace.
 * HOLD uses internal V.21, A/C, S and demodulated R/E to gate acquisition
 * and data entry. TRN/R/E transmit sequence is scheduled; HOLD receives clean-line
 * 128-QAM payload from the internal PCM. No external line input. */
#include "v32_live.h"
#include "v32_fixture.h"
#include "sine256.h"
#include "reverse6.h"
#define FNV 2166136261u
#define STEP8(hz) ((uint32_t)(((uint64_t)(hz)*4294967296ULL+4000)/8000))
#define START_CALL 33597u
#define START_ANS 32957u
#define V8_ANSWER_END 32480u
#define SOURCE_END 101800u
#define LAB_RATE_SYMBOLS 480u
#define LAB_E_SYMBOLS 8u
#define LAB_LANE_DELAY 161u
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
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void v32_lane_start(v32_lane_t *s,unsigned role){
    s->reg=0;/* Native capture has a three-sample shaper/clock origin offset. */
    s->phase=0x53333333u; /* 117 degrees; arbitrary absolute carrier phase */
    s->train_crc=s->data_crc=FNV;
    s->role=role;s->ev=s->pos=s->train_count=s->data_count=s->diff=s->conv=s->baud=0;
    s->stream=s->pattern=s->acq_gate=s->acquired=s->sync_seen=s->test=s->trace_ready=s->train_trace_ready=s->control_ready=0;s->prbs=0x7fff;
    for(unsigned i=0;i<9;i++)s->i[i]=s->q[i]=0;
}
static void control_trace(v32_lane_t *s,unsigned p,unsigned shift,unsigned pair,unsigned kind){
    unsigned delay=s->test&&s->test!=V32_LOOP_DATA&&s->role?16:0;
    if(p<delay||((s->test?(p-delay)%4800:p)>=8))return;
    if(!shift)s->control_word=0;
    s->control_word|=pair<<shift;
    if(shift==14){s->control_ready=1;s->control_kind=kind;}
}
unsigned v32_lane_symbol(v32_lane_t *s,int *re,int *im){
    const event_t *events=s->role?answer:caller;
    unsigned n=s->role?sizeof answer/sizeof*answer:sizeof caller/sizeof*caller;
    unsigned k=255;const int8_t *map=v32_map_4800;
    unsigned before=s->train_count,at=s->test?before:s->pos;
    if(!s->test&&s->ev<n&&events[s->ev].kind==COND){if(at>=272)at-=272;else if(at>=256)at-=256;}
    if((s->test>=V32_LOOP_AC&&s->test<=V32_LOOP_E)||(s->test==V32_LOOP_DATA&&s->train_count<LAB_RATE_SYMBOLS+LAB_E_SYMBOLS)){
        unsigned p=s->train_count;
        unsigned kind=s->test==V32_LOOP_DATA?(p<LAB_RATE_SYMBOLS?V32_LOOP_R:V32_LOOP_E):s->test;
        switch(kind){
        case V32_LOOP_AC:k=s->role?(p&1?3:0):((p/160)&1?3:0);break;
        case V32_LOOP_S:k=p&1?2:0;break;
        case V32_LOOP_SBAR:k=p&1?1:3;break;
        case V32_LOOP_TRN:{
            unsigned b0=scramble(s,1),b1=scramble(s,1);k=b0|(b1<<1);s->diff=k;break;
        }
        case V32_LOOP_R:case V32_LOOP_E:{
            unsigned word=kind==V32_LOOP_E?0x999f:s->role?0x9990:0x9ff0,shift=(p&7)*2;
            unsigned pair=(word>>shift)&3;
            control_trace(s,s->test==V32_LOOP_DATA&&kind==V32_LOOP_E?p-LAB_RATE_SYMBOLS:p,shift,pair,kind==V32_LOOP_E?TRACE_E:TRACE_R);
            unsigned b0=scramble(s,pair&1),b1=scramble(s,pair>>1);
            k=s->diff=diff4[s->diff][b0|(b1<<1)];break;
        }
        }
        s->train_count++;s->train_crc=(s->train_crc^k)*16777619u;
    }else if(!s->test&&s->ev<n){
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
            unsigned pair=(word>>shift)&3;
            control_trace(s,p,shift,pair,e.kind==E?TRACE_E:TRACE_R);
            unsigned b0=scramble(s,pair&1),b1=scramble(s,pair>>1);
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
        unsigned p=s->data_count,q=0,raw=0;
        unsigned is_payload=p>=128&&s->test!=V32_LOOP_B1;
        if(!is_payload)raw=63;
        else{
            unsigned j=(p-128)*6;
            if(s->role||(s->stream&&s->pattern==V32_FLAGS))raw=(0x7e7e>>(j&7))&63;
            else if(s->stream){
                if(s->pattern==V32_ALT)raw=0x15;
                else{
                    raw=reverse6[s->prbs>>9];
                    s->prbs=((s->prbs<<6)|(((s->prbs>>9)^(s->prbs>>8))&63))&0x7fff;
                }
            }else {
                unsigned byte=j>>3,shift=j&7;
                unsigned pair=v32_caller_bits[byte];
                if(shift>2)pair|=(unsigned)v32_caller_bits[byte+1]<<8;
                raw=(pair>>shift)&63;
            }
        }
        unsigned reg=s->reg;
        q=raw^reverse6[(reg>>17)&63]^(s->role?reverse6[(reg<<1)&63]:reverse6[(reg>>12)&63]);
        if(s->role)q^=(q&1)<<5;
        s->reg=((reg<<6)|reverse6[q])&0x7fffff;
        s->diff=(s->diff+(q&3))&3;s->conv=trellis[s->conv][s->diff];
        k=((q<<1)&0x78)|(s->diff<<1)|(s->conv>>2);
        map=v32_map_14400;s->data_count++;s->data_crc=(s->data_crc^k)*16777619u;
        /* Bounded diagnostic snapshots, 8 actual TX symbols (48 DTE bits)
         * every 4800 symbols. These are not received or decoded data. */
        unsigned b1=s->test==V32_LOOP_B1||p<128;
        unsigned base=b1?0:128;
        if(p>=base){
            unsigned j=(p-base)%4800;
            if(j<8){
                if(!j)for(unsigned x=0;x<6;x++)s->trace_dte[x]=0;
                unsigned shift=(j*6)&7,byte=(j*6)>>3;
                s->trace_dte[byte]|=(uint8_t)(raw<<shift);
                if(shift>2)s->trace_dte[byte+1]|=(uint8_t)(raw>>(8-shift));
                s->trace_qam[j]=(uint8_t)k;
                if(j==7){s->trace_ready=1;s->trace_kind=b1?TRACE_B1:TRACE_DTE;}
            }
        }
    }
    if(s->train_count!=before){
        unsigned delay=s->test&&s->test!=V32_LOOP_DATA&&s->role?16:0;
        unsigned j=at>=delay?(s->test?(at-delay)%4800:at):8;
        if(j<8){s->trace_train[j]=(uint8_t)k;if(j==7)s->train_trace_ready=1;}
    }
    *re=k==255?0:map[k*2];*im=k==255?0:map[k*2+1];return k;
}
static int8_t clip(int32_t v){
    if(v>127)v=127;if(v< -127)v=-127;return (int8_t)v;
}
/* Keep the two FIR calls separate: ARM7 register pressure and spills
 * in the combined unrolled I/Q filter cost more than a call. */
__attribute__((noinline)) static int32_t tx_filter(const int16_t *x,const int16_t *c){
    int32_t sum=0;
    for(unsigned j=0;j<9;j++)sum+=x[j]*c[j];
    return sum;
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
    int32_t i=tx_filter(s->i,c),q=tx_filter(s->q,c);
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
#if defined(__arm__) && !defined(__APPLE__)
static v32_trace_event_t trace_buffer[V32_TRACE_CAP] __attribute__((section(".ewram")));
#endif
__attribute__((noinline)) static void trace_add(v32_live_t *s,unsigned lane,unsigned dir,unsigned kind,const uint8_t *bytes,unsigned n){
    v32_trace_event_t *e=&s->trace[s->trace_head];
    unsigned meta=lane|(dir<<8)|(kind<<16)|(n<<24);
    uint32_t h=(s->trace_crc^s->t)*16777619u;h=(h^meta)*16777619u;
    uint32_t lo=0,hi=0;
    for(unsigned i=0;i<n&&i<4;i++){unsigned b=bytes[i];lo|=b<<(i*8);h=(h^b)*16777619u;}
    for(unsigned i=4;i<n;i++){unsigned b=bytes[i];hi|=b<<((i-4)*8);h=(h^b)*16777619u;}
    e->stamp=s->t;e->meta=meta;e->packed[0]=lo;e->packed[1]=hi;
    s->trace_crc=h;s->trace_head=(s->trace_head+1)&(V32_TRACE_CAP-1);
    if(s->trace_count<V32_TRACE_CAP)s->trace_count++;
    s->trace_total++;
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
const v32_trace_event_t *v32_trace_get(const v32_live_t *s,unsigned index){
    if(index>=s->trace_count)return 0;
    return &s->trace[(s->trace_head-s->trace_count+index)&(V32_TRACE_CAP-1)];
}
/* Reassemble actual emitted V.21 bits into complete TX frame payloads.
 * No source bytes are copied into the receive side of the trace. */
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static unsigned mod30(unsigned n){return n%30;}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static unsigned mod70(unsigned n){return n%70;}
static void tx_note(v32_live_t *s,unsigned lane,unsigned phase,unsigned ord,unsigned bit){
    v32_tx_trace_t *q=&s->tx_trace[lane];
    if(q->phase==phase&&q->ordinal==ord)return;
    if(q->phase==V32_CI||q->phase==V32_CJ||q->phase==V32_MENU){
        unsigned end=q->phase==V32_MENU?69:29;
        if(q->slot==end){
            unsigned kind=q->phase==V32_CI?TRACE_CI:q->phase==V32_CJ?TRACE_CJ:lane?TRACE_JM:TRACE_CM;
            trace_add(s,lane,TRACE_TX,kind,q->payload,q->phase==V32_MENU?6:q->phase==V32_CI?2:3);
        }
    }
    q->phase=phase;q->ordinal=ord;
    q->slot=phase==V32_MENU?mod70(ord):mod30(ord);
    if(phase!=V32_CI&&phase!=V32_CJ&&phase!=V32_MENU)return;
    unsigned pre=phase==V32_CJ?0:10;
    if(q->slot<pre)return;
    unsigned at=q->slot-pre,pos=at%10,idx=at/10;
    if(!pos)q->byte=0;
    else if(pos<9)q->byte|=bit<<(pos-1);
    else q->payload[idx]=(uint8_t)q->byte;
}
static void rx_push_trace(v32_live_t *s,unsigned lane,v21_rx_t *r,int8_t x){
    unsigned count=r->byte_count,cj=r->cj;
    v21_rx_push(r,x);
    if(r->byte_count!=count){
        unsigned n=r->byte_count-count;
        trace_add(s,lane,TRACE_RX,n==2?TRACE_CI:lane?TRACE_CM:TRACE_JM,r->frame,n);
    }
    if(r->cj!=cj){
        uint8_t bytes[3]={0,0,0};
        for(unsigned i=0;i<3;i++)for(unsigned j=0;j<8;j++)
            bytes[i]|=((r->shift>>(28-i*10-j))&1)<<j;
        trace_add(s,lane,TRACE_RX,TRACE_CJ,bytes,3);
    }
}
static void trace_det(v32_live_t *s,unsigned lane,unsigned kind){trace_add(s,lane,TRACE_DET,kind,0,0);}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static int8_t v8(v32_live_t *s,unsigned role,unsigned t){
    static const uint8_t ci[]={0x00,0xc1},menu[]={0xe0,0xc1,0x05,0x13,0x10,0x2a};
    unsigned bit=0,start=0,active=0,phase=V32_IDLE,ord=0;
    if(!role){
        if(t>=7840&&t<11040){start=7840;ord=(t-start)*3/80;bit=framed(ord%30,ci,2);phase=V32_CI;active=1;}
        else if(t>=20160&&t<31360){start=20160;ord=(t-start)*3/80;bit=framed(ord%70,menu,6);phase=V32_MENU;active=1;}
        else if(t>=31360&&t<32160){ord=(t-31360)*3/80;start=20160;bit=ord%10==9;phase=V32_CJ;active=1;}
    }else{
        if(t>=7680&&t<24480){
            uint32_t dt=t-7680;
            unsigned p=(dt*STEP8(2100)+(dt/3600%2?0x80000000u:0))>>24;
            int32_t am=(sine256[(dt*STEP8(15))>>24]>>3)+16384;
            return clip((sine256[p]*am)>>23);
        }
        if(t>=25080&&t<V8_ANSWER_END){start=25080;ord=(t-start)*3/80;bit=framed(ord%70,menu,6);phase=V32_MENU;active=1;}
    }
    if(!active){s->v8phase[role]=0;tx_note(s,role,V32_IDLE,0,0);return 0;}
    tx_note(s,role,phase,ord,bit);
    unsigned ix=s->v8phase[role]>>24;
    s->v8phase[role]+=role?(bit?STEP8(1650):STEP8(1850)):(bit?STEP8(980):STEP8(1180));
    return (int8_t)(sine256[ix]>>9);
}
/* 80-sample coherent detector, independent of the transmitting DDS and
 * symbol counter. Constant A or C is centred at 1800 Hz; alternating
 * antipodal AC produces sidebands at 600 and 3000 Hz. */
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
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
    unsigned phase=hold_phase(s,role,t),bit,ord;
    if(phase==V32_CI&&role){
        tx_note(s,role,V32_IDLE,0,0);
        uint32_t dt=t-s->ans_start;
        unsigned p=(dt*STEP8(2100)+(dt/3600%2?0x80000000u:0))>>24;
        int32_t am=(sine256[(dt*STEP8(15))>>24]>>3)+16384;
        return clip((sine256[p]*am)>>23);
    }
    if(phase==V32_CI){ord=(t-CI_START)*3/80;bit=framed(ord%30,ci,2);}
    else if(phase==V32_MENU){ord=(t-(role?s->jm_start:s->cm_start))*3/80;bit=framed(ord%70,menu,6);}
    else if(phase==V32_CJ){ord=(t-s->cm_end)*3/80;bit=ord%10==9;}
    else{s->v8phase[role]=0;tx_note(s,role,V32_IDLE,0,0);return 0;}
    tx_note(s,role,phase,ord,bit);
    unsigned ix=s->v8phase[role]>>24;
    s->v8phase[role]+=role?(bit?STEP8(1650):STEP8(1850)):(bit?STEP8(980):STEP8(1180));
    return (int8_t)(sine256[ix]>>9);
}
static void hold_receive(v32_live_t *s,unsigned t){
    int8_t x=s->mute&1?0:s->x,y=s->mute&2?0:s->y;
    if(!s->v8_result){
        rx_push_trace(s,1,&s->rx_low,x);rx_push_trace(s,0,&s->rx_high,y);
        if(s->cm_start==NEVER)answer_tone_push(&s->tone,y);
        if(s->ans_start==NEVER&&s->rx_low.ci&&s->rx_low.last_ci==0xc1)
            s->ans_start=t+160;
        if(s->cm_start==NEVER&&s->tone.detected){
            trace_det(s,0,TRACE_ANS);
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
            if(s->ac[0].detected){s->training_start[0]=t+400;trace_det(s,0,TRACE_AC);}
        }
        if(t>=s->training_start[0]&&!s->ac[1].detected){
            v32_acq_push(&s->ac[1],x);
            if(s->ac[1].detected){trace_det(s,1,TRACE_A);s->lane[0].acquired=s->lane[1].acquired=1;s->acq_result=1;}
        }
    }else if(!s->sync_result){
        /* The two independent S detectors listen to the actual line samples.
         * Both must see synchronization before B1/data can begin. */
        if(!s->sync[0].detected){v32_acq_push(&s->sync[0],y);if(s->sync[0].detected)trace_det(s,0,TRACE_S);}
        if(!s->sync[1].detected){v32_acq_push(&s->sync[1],x);if(s->sync[1].detected)trace_det(s,1,TRACE_S);}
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
static int8_t loop_v8(v32_live_t *s,unsigned lane,unsigned t){
    static const uint8_t ci[]={0x00,0xc1},menu[]={0xe0,0xc1,0x05,0x13,0x10,0x2a};
    unsigned ord=t*3/80,bit=0,phase=V32_IDLE;
    if(s->mode==V32_LOOP_ANS&&lane){
        unsigned p=(t*STEP8(2100)+(t/3600%2?0x80000000u:0))>>24;
        int32_t am=(sine256[(t*STEP8(15))>>24]>>3)+16384;
        return clip((sine256[p]*am)>>23);
    }
    if(s->mode==V32_LOOP_CI&&!lane){phase=V32_CI;bit=framed(ord%30,ci,2);}
    if(s->mode==V32_LOOP_MENU){phase=V32_MENU;bit=framed(ord%70,menu,6);}
    if(s->mode==V32_LOOP_CJ&&!lane){phase=V32_CJ;bit=ord%10==9;}
    if(phase==V32_IDLE)return 0;
    tx_note(s,lane,phase,ord,bit);
    unsigned ix=s->v8phase[lane]>>24;
    s->v8phase[lane]+=lane?(bit?STEP8(1650):STEP8(1850)):(bit?STEP8(980):STEP8(1180));
    return (int8_t)(sine256[ix]>>9);
}
static void rate_monitor(v32_live_t *s,unsigned laboratory){
    for(unsigned lane=0;lane<2;lane++){
        v32_rate_rx_t *rx=&s->rate_rx[lane];
        if(rx->last_e||(laboratory&&s->mode==V32_LOOP_R&&rx->last_r)||
           (!laboratory&&!s->sync[lane].detected))continue;
        /* In independent endless lab loops, stagger acquisition of the
         * second receiver by 80 ms to keep both timing scans from peaking
         * in the same four-sample audio block. No TX timing is supplied. */
        if(laboratory&&lane==1&&s->source_time-s->lab_start<640)continue;
        int8_t sample=lane?(s->mute&1?0:s->x):(s->mute&2?0:s->y);
        v32_rate_rx_push(rx,sample);
        if(rx->event){
            uint8_t bytes[2]={(uint8_t)rx->word,(uint8_t)(rx->word>>8)};
            trace_add(s,lane,TRACE_RX,rx->event==V32_RATE_R?TRACE_R:TRACE_E,bytes,2);
            if((!laboratory||s->mode==V32_LOOP_DATA)&&rx->event==V32_RATE_E){
                v32_qam_rx_t *q=&s->qam_rx[lane];unsigned slot=rx->clock+rx->offset;
                if(slot>=10)slot-=10;q->slot=slot?slot-1:9;
                q->scrambler=rx->candidate.scrambler;q->state=QAM_TRAIN;
            }
        }
    }
    if(s->rate_rx[0].last_e&&s->rate_rx[1].last_e){
        if(laboratory||((s->rate_rx[0].last_e&0x1660)==0x1000&&(s->rate_rx[1].last_e&0x1660)==0x1000))s->rate_result=1;
        else{s->rate_result=2;s->stage=REF_END;}
    }
}
static void qam_monitor(v32_live_t *s){
    for(unsigned lane=0;lane<2;lane++){
        v32_qam_rx_t *rx=&s->qam_rx[lane];
        if(!rx->state||rx->state==QAM_FAIL)continue;
        int8_t sample=lane?(s->mute&1?0:s->x):(s->mute&2?0:s->y);
        v32_qam_rx_push(rx,sample);
        if(rx->event)trace_add(s,lane,TRACE_RX,TRACE_DTE,rx->trace,6);
    }
}
/* Lab-only reacquisition: a local signal-loss/error event starts a real
 * new R/E+B1 preamble, not a fabricated CONNECT or a standards retrain. */
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static void lab_loss(v32_live_t *s,unsigned t){
    unsigned lane=s->qam_rx[1].state==QAM_FAIL||!s->rate_rx[1].last_e?1:0;
    trace_det(s,lane,TRACE_LOSS);
    s->lab_retry_at=t+640;s->lab_reset_step=1;
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static void lab_quiet(v32_live_t *s,unsigned t){
    s->x=s->y=0;
    if(s->mute||t<s->lab_retry_at)return;
    if(s->lab_reset_step<=2){
        unsigned lane=s->lab_reset_step-1;
        v32_lane_t *l=&s->lane[lane];unsigned pat=l->pattern;
        v32_lane_start(l,lane);l->test=V32_LOOP_DATA;l->stream=1;l->pattern=pat;
        v32_rate_rx_init(&s->rate_rx[lane],lane^1,0);v32_qam_rx_init(&s->qam_rx[lane],lane^1,0,0);
        s->qam_rx[lane].state=QAM_IDLE;s->lab_reset_step++;s->lab_retry_at=t+8;
    }else{
        s->rate_result=0;s->lab_start=t+1;s->lab_reset_step=0;s->lab_retries++;
        trace_det(s,0,TRACE_RESTART);
    }
}
static void loop_receive(v32_live_t *s){
    int8_t x=s->mute&1?0:s->x,y=s->mute&2?0:s->y;
    switch(s->mode){
    case V32_LOOP_CI:case V32_LOOP_MENU:case V32_LOOP_CJ:
        rx_push_trace(s,1,&s->rx_low,x);rx_push_trace(s,0,&s->rx_high,y);break;
    case V32_LOOP_ANS:
        if(!s->tone.detected){answer_tone_push(&s->tone,y);if(s->tone.detected)trace_det(s,0,TRACE_ANS);}break;
    case V32_LOOP_AC:
        if(!s->ac[0].detected){v32_acq_push(&s->ac[0],y);if(s->ac[0].detected)trace_det(s,0,TRACE_AC);}
        if(!s->ac[1].detected){v32_acq_push(&s->ac[1],x);if(s->ac[1].detected)trace_det(s,1,TRACE_A);}
        break;
    case V32_LOOP_R:case V32_LOOP_E:rate_monitor(s,1);break;
    case V32_LOOP_S:case V32_LOOP_SBAR:
        if(!s->sync[0].detected){v32_acq_push(&s->sync[0],y);if(s->sync[0].detected)trace_det(s,0,TRACE_S);}
        if(!s->sync[1].detected){v32_acq_push(&s->sync[1],x);if(s->sync[1].detected)trace_det(s,1,TRACE_S);}
        break;
    default:break; /* TRN and B1 loops are TX-only; HOLD and DATA have payload RX. */
    }
}
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void v32_live_start(v32_live_t *s,unsigned mode){
    s->mode=mode;s->stage=mode>=V32_LOOP_CI?REF_TRAIN:REF_DIAL;s->t=0;s->crc=FNV;s->source_crc=FNV;s->source_count=0;
    s->frac=128;s->source_time=0;s->v8phase[0]=s->v8phase[1]=0;s->x=s->y=0;
    v32_lane_start(&s->lane[0],0);v32_lane_start(&s->lane[1],1);
    s->lane[0].stream=s->lane[1].stream=!!mode;
    s->lane[0].acq_gate=s->lane[1].acq_gate=mode==V32_HOLD;
    for(unsigned i=0;i<2;i++)s->lane[i].test=mode>=V32_LOOP_AC?mode:0;
    s->v8_result=s->acq_result=s->sync_result=s->rate_result=s->mute=0;
    s->lab_start=s->lab_retry_at=s->lab_reset_step=s->lab_retries=0;
    v32_qam_rx_init(&s->qam_rx[0],1,0,0);v32_qam_rx_init(&s->qam_rx[1],0,0,0);
    s->qam_rx[0].state=s->qam_rx[1].state=QAM_IDLE;
    v32_rate_rx_init(&s->rate_rx[0],1,mode==V32_LOOP_E);v32_rate_rx_init(&s->rate_rx[1],0,mode==V32_LOOP_E);
    #if defined(__arm__) && !defined(__APPLE__)
    s->trace=trace_buffer;
#endif
    s->trace_head=s->trace_count=s->trace_total=0;s->trace_crc=FNV;
    for(unsigned i=0;i<2;i++){s->tx_trace[i].phase=V32_IDLE;s->tx_trace[i].ordinal=0;s->tx_trace[i].slot=0;}
    s->ci_end=s->ans_start=s->ans_end=s->cm_start=s->cm_end=s->cj_end=s->jm_start=s->jm_end=NEVER;
    s->training_start[0]=s->training_start[1]=NEVER;
    v21_rx_init_profile(&s->rx_low,0,8000,6);v21_rx_init_profile(&s->rx_high,1,8000,6);
    answer_tone_init_rate(&s->tone,8000);v32_acq_init(&s->ac[0],1);v32_acq_init(&s->ac[1],0);
    v32_acq_init(&s->sync[0],2);v32_acq_init(&s->sync[1],2);
}
void v32_live_next(v32_live_t *s,int8_t *a,int8_t *b){
    *a=*b=0;if(s->stage==REF_READY||s->stage==REF_END)return;
    if(s->mode>=V32_LOOP_CI&&s->t<64){/* 7.8 ms on-hook setup guard */}
    else if(s->mode<V32_LOOP_CI&&s->t<REF_PREFIX){*a=dial(s->t);}
    else {
        if(s->frac>=128){
            s->frac-=128;
            unsigned t=s->source_time++;
            if(!s->mode&&t>=SOURCE_END){s->stage=REF_END;return;}
            if(s->mode==V32_LOOP_DATA){
                if(s->lab_reset_step)lab_quiet(s,t);
                else{s->x=v32_lane_sample(&s->lane[0]);s->y=t-s->lab_start>=LAB_LANE_DELAY?v32_lane_sample(&s->lane[1]):0;}
            }else if(s->mode>=V32_LOOP_CI){
                s->x=s->mode<V32_LOOP_AC?loop_v8(s,0,t):v32_lane_sample(&s->lane[0]);
                s->y=s->mode<V32_LOOP_AC?loop_v8(s,1,t):v32_lane_sample(&s->lane[1]);
                loop_receive(s);
            }else if(s->mode==V32_HOLD){
                s->x=t<s->training_start[0]?hold_v8(s,0,t):v32_lane_sample(&s->lane[0]);
                s->y=t<s->training_start[1]?hold_v8(s,1,t):v32_lane_sample(&s->lane[1]);
                if(!s->sync_result)hold_receive(s,t);

            }else{
                s->x=t<START_CALL?v8(s,0,t):v32_lane_sample(&s->lane[0]);
                s->y=t<START_ANS?v8(s,1,t):v32_lane_sample(&s->lane[1]);
            }
            if(s->mode==V32_HOLD||(s->mode==V32_LOOP_DATA&&!s->lab_reset_step&&t>=s->lab_start)){
                unsigned lab=s->mode==V32_LOOP_DATA;
                if(s->qam_rx[0].state||s->qam_rx[1].state)qam_monitor(s);
                if(!s->rate_result&&(lab||s->sync[0].detected||s->sync[1].detected))rate_monitor(s,lab);
                unsigned missing=!s->rate_result&&(s->lane[0].data_count>=128||s->lane[1].data_count>=128);
                if(lab){
                    if(missing||s->qam_rx[0].state==QAM_FAIL||s->qam_rx[1].state==QAM_FAIL)lab_loss(s,t);
                }else if(missing){s->rate_result=2;s->stage=REF_END;}
                if(s->stage==REF_END)return;
            }
            for(unsigned lane=0;lane<2;lane++){
                v32_lane_t *l=&s->lane[lane];
                if(l->trace_ready){
                    trace_add(s,lane,TRACE_TX,l->trace_kind,l->trace_dte,6);
                    trace_add(s,lane,TRACE_TX,TRACE_QAM,l->trace_qam,8);l->trace_ready=0;
                }
                if(l->train_trace_ready){
                    trace_add(s,lane,TRACE_TX,TRACE_TSYM,l->trace_train,8);l->train_trace_ready=0;
                }
                if(l->control_ready){
                    uint8_t word[2]={(uint8_t)l->control_word,(uint8_t)(l->control_word>>8)};
                    trace_add(s,lane,TRACE_TX,l->control_kind,word,2);l->control_ready=0;
                }
            }
            s->source_count++;
            s->source_crc=(s->source_crc^(uint8_t)s->x)*16777619u;
            s->source_crc=(s->source_crc^(uint8_t)s->y)*16777619u;
            if(s->mode>=V32_LOOP_CI)s->stage=s->mode==V32_LOOP_DATA&&!s->lab_reset_step&&s->lane[0].data_count>=128&&s->lane[1].data_count>=128?REF_DATA:REF_TRAIN;
            else if(!s->mode&&s->lane[0].data_count==V32_DATA_SYMBOLS&&s->lane[1].data_count==V32_DATA_SYMBOLS)s->stage=REF_RELEASE;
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
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
unsigned v32_live_phase(const v32_live_t *s,unsigned role){
    if(s->stage==REF_READY||s->stage==REF_END)return V32_IDLE;
    if(s->mode>=V32_LOOP_CI){
        switch(s->mode){
        case V32_LOOP_CI:return role?V32_IDLE:V32_CI;
        case V32_LOOP_ANS:return role?V32_CI:V32_IDLE;
        case V32_LOOP_MENU:return V32_MENU;
        case V32_LOOP_CJ:return role?V32_IDLE:V32_CJ;
        case V32_LOOP_AC:return V32_AC;
        case V32_LOOP_S:case V32_LOOP_SBAR:return V32_SYNC;
        case V32_LOOP_TRN:return V32_TRN;
        case V32_LOOP_R:case V32_LOOP_E:return V32_RATE;
        case V32_LOOP_B1:return V32_B1;
        case V32_LOOP_DATA:
            if(s->lab_reset_step||s->source_time<=s->lab_start||(role&&s->source_time-s->lab_start<LAB_LANE_DELAY))return V32_IDLE;
            if(s->lane[role].train_count<LAB_RATE_SYMBOLS+LAB_E_SYMBOLS)return V32_RATE;
            return s->lane[role].data_count<128?V32_B1:V32_DATA;
        default:return V32_DATA;
        }
    }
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
