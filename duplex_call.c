/* Two independent scripted sound sources. Both are evaluated against one
 * speaker clock, as a line monitor, not a receiver/negotiating modem. */
#include "duplex_call.h"
#include "protocol_fixture.h"
#ifdef GBA_NEGOTIATE
#define CALL_TAIL_MS 1200
#include "data_payload.h"
#include "dil_profiles.h"
#else
#define CALL_TAIL_MS 500
#endif
static uint32_t add(call_lane_t *lane,unsigned stage,uint32_t at,uint32_t duration)
{
    call_event_t *e=&lane->e[lane->count++];
    e->start=at;e->end=at+duration;e->stage=stage;
    return e->end;
}
#define A(stage,time) add(a,stage,time,stage_samples[stage])
#define D(stage,time) add(d,stage,time,stage_samples[stage])
/* Preserve the validated phase 2–4 synthesis after a negotiated V.8.
 * Only the start time of this later, still-scripted schedule changes. */
__attribute__((noinline))
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext")))
#endif
static void schedule_phase2(duplex_call_t *s,uint32_t t)
{
    call_lane_t *a=&s->caller,*d=&s->answer;
    uint32_t a_end,d_end;
    /* Phase 2: each endpoint's control-channel messages overlap. The
     * two probing intervals are separated, as in a real exchange. */
    t+=MS(80);
    a_end=A(INFO_A0,t);
    d_end=D(INFO_D0,t);
    a_end=A(TONE_A,a_end);
    d_end=D(TONE_B,d_end);
    t=a_end>d_end?a_end:d_end;
    a_end=A(L1,t);a_end=A(L2,a_end);
    d_end=D(PCM_L1,a_end+MS(80));d_end=D(PCM_L2,d_end);
    d_end=D(INFO_D1,d_end);
    a_end=A(INFO_A1,d_end-MS(35));
    /* Phase 3: analogue sender starts its primary channel. Sd starts
     * during the tail of Ja, which stops as Sd-bar arrives. */
    t=a_end+MS(100);
    a_end=A(UP_S,t);a_end=A(UP_SBAR,a_end);a_end=A(UP_PP,a_end);
    #ifdef GBA_NEGOTIATE
    const dil_profile_t *profile=&dil_profiles[dil_selection];
    a_end=add(a,UP_TRN,a_end,(profile->up_trn*RATE+3199)/3200);
    a_end=add(a,UP_JA,a_end,(profile->ja_n*profile->ja_reps/2*RATE+3199)/3200);
#else
    a_end=A(UP_TRN,a_end);a_end=A(UP_JA,a_end);
#endif
    d_end=D(SD,a_end-stage_samples[SD]-stage_samples[SD_BAR]);
    d_end=D(SD_BAR,d_end);
#ifdef GBA_NEGOTIATE
    d_end=add(d,TRN1D,d_end,(profile->trn1*128+124)/125);
    d_end=add(d,JD,d_end,(profile->jd_reps*72*128+124)/125);
#else
    d_end=D(TRN1D,d_end);d_end=D(JD,d_end);
#endif
    a_end=A(UP_S2,d_end-stage_samples[UP_S2]);
    d_end=D(JD_PRIME,d_end);
    a_end=A(UP_SBAR2,d_end);
    #ifdef GBA_NEGOTIATE
    d_end=add(d,DIL,d_end,(dil_profiles[dil_selection].samples*128+124)/125);
#else
    d_end=D(DIL,d_end);
#endif
    a_end=A(UP_S3,d_end-stage_samples[UP_S3]);
    a_end=A(UP_SBAR3,a_end);
    /* Phase 4: Ri runs throughout CPt. The digital start of MP permits
     * the analogue CP; CP and MP' are likewise concurrent. */
    d_end=D(RI,d_end);
    a_end=A(UP_CPT,d_end-stage_samples[UP_CPT]);
    d_end=D(RI_BAR,d_end);d_end=D(TRN2D,d_end);
    uint32_t mpstart=d_end;
    d_end=D(MP,mpstart);
    a_end=A(UP_CP,mpstart+MS(12));
    mpstart=d_end>a_end?d_end:a_end;
    d_end=D(MPA,mpstart);
    a_end=A(UP_CPA,mpstart+MS(12));
    t=d_end>a_end?d_end:a_end;
    d_end=D(ED,t);d_end=D(B1D,d_end);d_end=D(DATA,d_end);
    a_end=A(UP_E,t);a_end=A(UP_B1,a_end);a_end=A(UP_DATA,a_end);
    /* The negotiated receiver drains queued decisions during the
     * quiet tail; the scripted source keeps its original 500 ms. */
    s->end=(a_end>d_end?a_end:d_end)+MS(CALL_TAIL_MS);
}


#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void duplex_reset(duplex_call_t *s)
{
    call_lane_t *a=&s->caller,*d=&s->answer;
    a->count=a->index=d->count=d->index=0;
    tones_reset(&a->m);tones_reset(&d->m);
    tones_enter(&a->m,DONE);tones_enter(&d->m,DONE);
    uint32_t t=A(DIAL,0);
    t=A(DIGITS,t)+MS(900);
    A(CI,t);
    v21_rx_init(&s->rx_low,0);v21_rx_init(&s->rx_high,1);
#ifdef GBA_NEGOTIATE
    answer_tone_init(&s->tone);
    s->caller_v8=s->answer_v8=s->v8_result=s->mute=0;
    s->info_mask=s->info_failed=0;
    s->probe_index=s->probe_mask=s->probe_failed=0;
    s->sync_index=s->sync_mask=s->sync_failed=0;
    s->primary_mask=s->primary_failed=s->pp_good=s->pp_bad=s->trn_good=s->trn_bad=0;
    s->pp_crc=s->trn_crc=0;
    s->ja_frames=s->ja_bad=s->ja_hash=0;
    s->down_index=s->down_mask=s->down_failed=0;
    dil_rx_init(&s->dil);
    s->p4_index=s->p4_active=0;
    s->data_active=s->data_mask=s->data_failed=s->cp_mask=s->cp_failed=0;
    s->up_qam_active=0;s->fast_end=0;
#if defined(__arm__) && !defined(__APPLE__)
    s->up_qam.dec_read=s->up_qam.dec_write=s->up_qam.dec_peak=0;
    s->up_qam.bits.work=0;s->up_qam.symbol=0;
#endif
#if defined(__arm__) && !defined(__APPLE__)
    up_queue.write=up_queue.read=up_queue.peak=0;
#endif
    for(unsigned i=0;i<3;i++)s->cp_body[i]=0;
    s->v8_end=UINT32_MAX;
    s->end=t+MS(12000);
#else
    t+=MS(200);
    A(CM,t+MS(2200));
    uint32_t d_end=D(ANSAM,t);
    d_end=D(JM,d_end+MS(30));
    t=A(CJ,d_end-MS(100));
    schedule_phase2(s,t);
#endif
    s->t=0;s->stage=DIAL;s->overlap_samples=0;
#if !defined(__arm__) || defined(__APPLE__)
    s->source_symbols=0;s->up_symbols=0;
    s->source_crc=d->m.source_crc;s->dil_crc=d->m.dil_crc;s->up_crc=a->m.up_crc;
#endif
}

#ifdef GBA_NEGOTIATE
/* Both controllers are driven by decoded receive information. The only
 * timers are pacing/guard intervals, message boundary alignment and
 * timeout. The menus format the existing fixed V.90 offer. */
static uint32_t finish_menu(call_event_t *e,uint32_t now)
{
    uint32_t end=e->start+MS(300);
    while(end<=now)end+=MS(300);
    e->end=end;
    return end;
}
static void negotiate(duplex_call_t *s,int8_t left,int8_t right)
{
    call_lane_t *a=&s->caller,*d=&s->answer;
    uint32_t now=s->t;
    /* Fault injection is only exposed by the host regression. */
    v21_rx_push(&s->rx_low,(s->mute&1)?0:left);
    v21_rx_push(&s->rx_high,(s->mute&2)?0:right);
    if(!s->caller_v8)answer_tone_push(&s->tone,(s->mute&2)?0:right);
    if(s->v8_result)return;
    if(s->answer_v8==0 && s->rx_low.ci && s->rx_low.last_ci==0xc1){
        add(d,ANSAM,now+MS(20),MS(9000));s->answer_v8=1;
    }
    if(s->caller_v8==0 && s->tone.detected){
        uint32_t start=now+MS(1900);
        if(start<a->e[2].end+MS(30))start=a->e[2].end+MS(30);
        add(a,CM,start,MS(9000));s->caller_v8=1;
    }
    if(s->answer_v8==1 && v21_v90_offer(&s->rx_low,1) && s->rx_low.cm>=2){
        d->e[0].end=now+1;
        add(d,JM,now+MS(31),MS(9000));s->answer_v8=2;
    }
    if(s->caller_v8==1 && v21_v90_offer(&s->rx_high,2) && s->rx_high.jm>=2){
        uint32_t end=finish_menu(&a->e[3],now);
        A(CJ,end+MS(20));s->caller_v8=2;
    }
    if(s->answer_v8==2 && s->caller_v8==2 && s->rx_low.cj){
        uint32_t end=finish_menu(&d->e[1],now);
        if(end<a->e[4].end)end=a->e[4].end;
        s->v8_end=end;s->v8_result=1;
        schedule_phase2(s,end);
    }
}
/* Schedule defines expected receive windows, not their acceptance. */
static void receive_info(duplex_call_t *s,int8_t left,int8_t right)
{
    uint32_t t=s->t-1;
    for(unsigned lane=0;lane<2;lane++){
        unsigned n=lane+((s->info_mask&(1u<<lane))?2:0);
        if(s->info_mask&(1u<<n))continue;
        const call_event_t *e=lane?&s->answer.e[n==1?2:6]:&s->caller.e[n==0?5:9];
        if(t<e->start)continue;
        info_rx_t *r=&s->info[lane];
        if(t==e->start)info_rx_init(r,RATE,lane?1200:2400,n==0?49:n==1?62:n==2?70:109,4200);
        info_rx_push(r,(s->mute&(1u<<lane))?0:(lane?right:left));
        if(r->valid){s->info_mask|=1u<<n;
            s->info_prefix[n]=((uint32_t)r->body[0]<<24)|((uint32_t)r->body[1]<<16)|((uint32_t)r->body[2]<<8)|r->body[3];
        }
        if(t+1==e->end && !r->valid){
            s->info_failed=n+1;s->end=s->t;
            s->stage=DONE;return;
        }
    }
}

/* Probe windows are locally timed; a real spectrum and actual L1/L2
 * energy ratio must qualify before the next stage is allowed to begin. */
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
static void receive_probe(duplex_call_t *s,int8_t left,int8_t right)
{
    unsigned n=s->probe_index,t=s->t-1;
    const call_event_t *e=n<2?&s->caller.e[7+n]:&s->answer.e[4+n-2];
    if(t<e->start+64)return; /* settle edge before spectrum acquisition */
    if(t==e->start+64)probe_rx_init(&s->probe);
    if(!s->probe.done)probe_rx_push(&s->probe,(s->mute&(n<2?1u:2u))?0:(n<2?left:right));
    if(s->probe.done&&t==e->start+64+5*PROBE_BLOCK+16){
        probe_rx_result(&s->probe,&s->probes[n]);
        if(s->probes[n].valid&&
            (!(n&1)||(s->probes[n-1].signal>2*s->probes[n].signal&&s->probes[n-1].signal<8*s->probes[n].signal)))
            s->probe_mask|=1u<<n;
    }
    if(t+1==e->end){
        if(!(s->probe_mask&(1u<<n))){
            s->probe_failed=n+1;s->end=s->t;s->stage=DONE;
        }else s->probe_index++;
    }
}

/* Initial analogue S/Sbar, then digital Sd/Sdbar. Timing is a local
 * receive window, but a real spectral signature and its phase
 * reversal determine whether the next stage may run. */
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext")))
#endif
__attribute__((noinline))
static void receive_sync(duplex_call_t *s,int8_t left,int8_t right)
{
    unsigned lane=s->sync_index,t=s->t-1;
    const call_event_t *e=lane?&s->answer.e[7]:&s->caller.e[10];
    if(t<e->start)return;
    if(t==e->start)sync_rx_init(&s->sync,lane,e->end-e->start,e[1].end-e[1].start);
    sync_rx_push(&s->sync,(s->mute&(1u<<lane))?0:(lane?(dil_selection==3?right*4:right):left));
    if(s->sync.s)s->sync_mask|=1u<<(lane*2);
    if(s->sync.bar)s->sync_mask|=2u<<(lane*2);
    if(t+1==e->end&&!s->sync.s){
        s->sync_failed=lane*2+1;s->end=s->t;s->stage=DONE;
    }else if(t+1==e[1].end){
        if(!s->sync.bar){s->sync_failed=lane*2+2;s->end=s->t;s->stage=DONE;}
        else s->sync_index++;
    }
}

/* PP calibrates gain from received symbols; verify held-out PP symbols,
 * then descramble directly sliced TRN without source state. */
__attribute__((noinline))

#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext")))
#endif
static void receive_primary(duplex_call_t *s,int8_t left)
{
    unsigned n=s->primary_mask?1:0,t=s->t-1;
    const call_event_t *e=&s->caller.e[12+n];
    if(t<e->start)return;
    if(t==e->start){if(n)primary_rx_trn(&s->primary);else primary_rx_init(&s->primary);}
    primary_rx_push(&s->primary,(s->mute&1)?0:left);
    if(t+1==e->end){
        if(!n){
            s->pp_good=s->primary.pp_good;s->pp_bad=s->primary.pp_bad;s->pp_crc=s->primary.pp_crc;
            if(s->primary.lock&&s->pp_good>=192&&!s->pp_bad)s->primary_mask|=1;
            else s->primary_failed=1;
        }else{
            s->trn_good=s->primary.trn_good;s->trn_bad=s->primary.trn_bad;s->trn_crc=s->primary.trn_crc;
            if(s->trn_good>=dil_profiles[dil_selection].up_trn*2-146&&!s->trn_bad)s->primary_mask|=2;
            else s->primary_failed=2;
        }
        if(s->primary_failed){s->end=s->t;s->stage=DONE;}
    }
}

/* Three complete Ja repeats occur before Sd begins, so the primary
 * receiver's union can be released without simultaneous FIR/sync state. */
#if defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
__attribute__((minsize))
#endif
__attribute__((noinline))

#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext")))
#endif
static void receive_ja(duplex_call_t *s,int8_t left)
{
    unsigned t=s->t-1,start=s->caller.e[14].start;
    if(t<start)return;
    if(t==start)primary_rx_ja(&s->primary);
    if(t>=s->answer.e[7].start){s->ja_bad=1;}
    else{
        primary_rx_push(&s->primary,(s->mute&1)?0:left);
        if(s->primary.trn_bad||s->primary.ja_bad)s->ja_bad=1;
        if(s->primary.ja_frames==dil_profiles[dil_selection].ja_accept){
            s->ja_hash=s->primary.ja_first_hash;
            /* Digital side currently implements this measurement
             * descriptor only; reject a different valid request. */
            if(dil_selection!=4||s->ja_hash==0x52c3be50u)s->ja_frames=s->primary.ja_frames;
            else s->ja_bad=1;
        }
    }
    if(s->ja_bad){s->primary_failed=3;s->end=s->t;s->stage=DONE;}
}

/* Recover the delayed DS0 polarity from the actual speaker samples.
 * TRN1d learns the GPC state from waveform; Jd is checked for sync,
 * CRC and repeat consistency rather than compared against TX bits.
 * Account for one DS0 of smoothing delay at each stage boundary. */
__attribute__((noinline))
static void receive_down(duplex_call_t *s,int8_t right)
{
    unsigned n=s->down_index,t=s->t-1;
    const call_event_t *e=&s->answer.e[9+n];
    if(t<e->start)return;
    if(t==e->start){if(!n)pcm_train_init(&s->down);else pcm_train_enter(&s->down,n);}
    pcm_train_push(&s->down,(s->mute&2)?0:(dil_selection==3?right*4:right));
    if(t==e->start){
        if(n==1&&(s->down.trn_good!=dil_profiles[dil_selection].trn1||s->down.trn_bad))s->down_failed=1;
        if(n==2&&(s->down.frames!=dil_profiles[dil_selection].jd_reps||s->down.frame_bad))s->down_failed=2;
        if(n==3){
            if(s->down.prime_good!=12||s->down.prime_bad)s->down_failed=3;
            else{s->down_mask|=4;s->down_index=4;}
        }
    }
    if(t+1==e->end&&n<3){
        if(!n){
            if(s->down.trn_good==dil_profiles[dil_selection].trn1-1&&!s->down.trn_bad)s->down_mask|=1;
            else s->down_failed=1;
        }else if(n==1){
            if(s->down.frames==dil_profiles[dil_selection].jd_reps-1&&s->down.frame_pos==71&&pcm_train_partial_ok(&s->down))s->down_mask|=2;
            else s->down_failed=2;
        }else if(s->down.prime_good!=11||s->down.prime_bad)s->down_failed=3;
        if(!s->down_failed)s->down_index++;
    }
    if(s->down_failed){s->end=s->t;s->stage=DONE;}
}

/* Feed actual right-channel PCM through the phase-4 receiver. Stage
 * boundaries remain locally timed; the receive pipeline spans them. */
#if defined(__clang__) && defined(__arm__) && !defined(__APPLE__)
__attribute__((minsize))
#endif
__attribute__((noinline))
static void receive_p4(duplex_call_t *s,int8_t right)
{
    unsigned t=s->t-1,n=s->p4_index;
    const call_event_t *e=&s->answer.e[13+n];
    if(t<e->start)return;
    if(t==e->start){
        if(!n){
            unsigned count[6];
            for(unsigned k=0;k<6;k++){
                const call_event_t *q=&s->answer.e[13+k];
                count[k]=((q->end-q->start-1)*125>>7)+1;
            }
            phase4_init(&s->p4,count);s->p4_active=1;
        }else phase4_enter(&s->p4);
    }
    phase4_push(&s->p4,(s->mute&2)?0:right);
    if(t+1==e->end)s->p4_index++;
    if(s->p4.failed){s->end=s->t;s->stage=DONE;}
}

/* Start each local receive window at CPt/CP/CP'. The repeated frame
 * sync recovers after the FIR delay and GPa self-synchronization.
 * Two independently CRC-valid, matching frames qualify this profile. */
__attribute__((noinline))
static void receive_cp(duplex_call_t *s,int8_t left)
{
    unsigned n=(s->cp_mask&1)?((s->cp_mask&2)?2:1):0;
    const call_event_t *e=&s->caller.e[19+n];
    unsigned t=s->t-1;
    if(t<e->start)return;
    if(t==e->start)cp_rx_init(&s->cp);
    cp_rx_push(&s->cp,(s->mute&1)?0:left);
    if(s->cp.frames>=2){
        unsigned h=s->cp.first_header,mask=s->cp.first_rate_mask;
        unsigned drn=(h>>2)&31,ack=h>>15,compat=(h>>1)&1;
        /* The data mapper still supports only the shipped fixed profile.
         * Reject other CRC-valid descriptors rather than claim to apply them. */
        const uint32_t supported[3]={0x1e10ff17u,0xd047345du,0x88254bb9u};
        if(s->cp.rejected||s->cp.first_hash!=supported[n]||!mask||compat!=(n!=0)||ack!=(n==2)||
           drn!=(n?22:4)||(n==2&&(h!=((s->cp_body[1]&65535u)^0x8000u)||mask!=(s->cp_body[1]>>16))))s->cp_failed=n+1;
        else{
            s->cp_body[n]=h|(mask<<16);s->cp_mask|=1u<<n;
#if defined(__arm__) && !defined(__APPLE__)
            if(s->cp_mask==7)tones_overlay_begin_data();
#endif
        }
    }else if(t+1==e->end)s->cp_failed=n+1;
    if(s->cp_failed){s->end=s->t;s->stage=DONE;}
}

/* Actual signed line PCM feeds a separate decoder, not TX bit state.
 * Start B1 at its own clock; continue GPC/sign and echo state into DATA. */
#if defined(__clang__) && defined(__arm__) && !defined(__APPLE__)
__attribute__((minsize))
#endif
__attribute__((noinline))
static void receive_data(duplex_call_t *s)
{
    unsigned t=s->t-1;
    const call_event_t *e=&s->answer.e[19+(s->data_mask!=0)];
    if(t<e->start)return;
    if(t>=e->end){
        if(s->data_mask==1){
            data_rx_tick(&s->data);
            if(s->data.pending_pos==7){
                if(s->data.frames==DATA_PAYLOAD_FRAMES&&s->data.bytes==DATA_PAYLOAD_BYTES&&s->data.byte_hash==DATA_PAYLOAD_HASH&&!s->data.bad_frames&&!s->data.failed)s->data_mask=3;
                else s->data_failed=3;
            }
        }
        if(s->data_failed){s->end=s->t;s->stage=DONE;}
        return;
    }
    if(t==e->start){
        if(!s->data_mask){data_rx_init(&s->data);s->data_active=1;}
        else data_rx_enter(&s->data);
    }
    data_rx_push(&s->data,(s->mute&2)?0:s->answer.m.line_value);
    if(s->data.failed)s->data_failed=s->data.failed;
    if(t+1==e->end){
        if(!s->data_mask){
            if(s->data.b1_good==2016&&!s->data.b1_bad&&s->p4.mask==63)s->data_mask=1;
            else s->data_failed=1;
        }
    }
    if(s->data_failed){s->end=s->t;s->stage=DONE;}
}

/* Qualification consumes only actual line samples. On ARM, an EWRAM
 * FIFO lets the receiver borrow spare cycles without delaying audio. */
static inline void up_qualified(duplex_call_t *s)
{
    if(s->up_qam.failed||(s->up_qam.symbol==118&&(s->up_qam.b1_bad||s->up_qam.b1_good!=26))){
        s->up_qam.failed=1;s->end=s->t;s->stage=DONE;
    }
}
#if defined(__arm__) && !defined(__APPLE__)
up_queue_t up_queue;
#ifdef GBA_AUDIO_DMA
extern uint32_t __late_overlay_start[],__late_overlay_end[];
#define up_queue_pcm ((int16_t *)__late_overlay_start)
#else
static int16_t up_queue_pcm[UP_QUEUE_N+19] __attribute__((section(".ewram")));
#endif
__attribute__((noinline)) unsigned duplex_drain_up(duplex_call_t *s)
{
    up_qam_rx_t *r=&s->up_qam;
    unsigned w=up_queue.write;
    if(r->symbol==128){
        r->next_q=((stage_samples[UP_B1]+35u)<<5)|10u;r->rot=0;
    }
    unsigned n=r->next_q>>5;
    if(n>=w){
        if(w>=stage_samples[UP_B1]+stage_samples[UP_DATA])up_queue.read=w;
        return 0;
    }
    unsigned frac=r->next_q&31,idx=n&(UP_QUEUE_N-1);
    /* A 19-sample mirrored tail keeps a reverse read contiguous at wrap. */
    if(idx<18)idx+=UP_QUEUE_N;
    up_qam_observe(r,&up_queue_pcm[idx],frac);
    /* 64/25 samples per symbol: advance by 3 (+11 fractional)
     * or 2 (-14 fractional). Avoid the divide in the RX hot path. */
    r->next_q+=frac<14?107u:50u;
    up_queue.read=n-18;
    up_qualified(s);
    return 1;
}

#endif
#if defined(__arm__) && !defined(__APPLE__)
static inline void enqueue_up(duplex_call_t *s){
    int sample=(s->mute&1)?0:s->caller.m.line_value;
    unsigned w=up_queue.write,lag=w-up_queue.read;
    if(lag>=UP_QUEUE_N){up_queue.peak=lag;s->up_qam.failed=1;s->end=s->t;s->stage=DONE;s->fast_end=0;return;}
    if(sample< -16384||sample>=16384){s->up_qam.failed=1;s->end=s->t;s->stage=DONE;s->fast_end=0;return;}
    unsigned idx=w&(UP_QUEUE_N-1);int16_t v=(int16_t)(sample>>4);
    up_queue_pcm[idx]=v;if(idx<19)up_queue_pcm[idx+UP_QUEUE_N]=v;
    up_queue.write=w+1;
 }
#endif
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext")))
#endif
__attribute__((noinline)) static void receive_up_qam(duplex_call_t *s)
{
    unsigned t=s->t-1;
    if(t==s->caller.e[23].start){
#if defined(__arm__) && !defined(__APPLE__) && defined(GBA_AUDIO_DMA)
        /* Phase-4 must be over before overwriting its IWRAM code. */
        if(s->p4.mask!=63||(uintptr_t)__late_overlay_end-(uintptr_t)__late_overlay_start<(UP_QUEUE_N+19)*2){
            s->up_qam.failed=1;s->end=s->t;s->stage=DONE;return;
        }
#endif
        up_qam_init(&s->up_qam);s->up_qam_active=1;
#if defined(__arm__) && !defined(__APPLE__)
        up_queue.write=up_queue.read=up_queue.peak=0;
#endif
    }
#if defined(__arm__) && !defined(__APPLE__)
    enqueue_up(s);
#else
    int sample=(s->mute&1)?0:s->caller.m.line_value;
    if(t==s->caller.e[24].start)up_qam_data(&s->up_qam);
    up_qam_push(&s->up_qam,sample);
    up_qualified(s);
#endif
}

#endif
static int8_t lane_sample(call_lane_t *lane,uint32_t t,unsigned *active)
{
    while(lane->index<lane->count&&t>=lane->e[lane->index].end){
        lane->index++;
        if(lane->index>=lane->count||t<lane->e[lane->index].start)tones_enter(&lane->m,DONE);
    }
    if(lane->index>=lane->count||t<lane->e[lane->index].start){*active=0;return 0;}
    call_event_t *e=&lane->e[lane->index];
    if(t==e->start)tones_enter(&lane->m,e->stage);
    *active=1;
    return tones_render(&lane->m);
}
void duplex_next(duplex_call_t *s,int8_t *left,int8_t *right)
{
#ifdef GBA_NEGOTIATE
    /* Stable duplex DATA: no phase dispatch until one bearer ends. */
    if(s->t<s->fast_end&&s->stage!=DONE){
        *left=tones_render(&s->caller.m);
#if defined(__arm__) && !defined(__APPLE__)
        *right=tones_data_render(&s->answer.m);
#else
        *right=tones_render(&s->answer.m);
#endif
        s->t++;s->overlap_samples++;
        data_rx_push(&s->data,(s->mute&2)?0:s->answer.m.line_value);
        if(s->data.failed){s->data_failed=s->data.failed;s->end=s->t;s->stage=DONE;s->fast_end=0;}
        else {
#if defined(__arm__) && !defined(__APPLE__)
            enqueue_up(s);
#else
            receive_up_qam(s);
#endif
        }
        goto stats;
    }
#endif
    *left=*right=0;
    if(s->t>=s->end){
#ifdef GBA_NEGOTIATE
        if(!s->v8_result)s->v8_result=2;
#endif
        s->stage=DONE;return;
    }
    unsigned a,d;
    *left=lane_sample(&s->caller,s->t,&a);
    *right=lane_sample(&s->answer,s->t,&d);
    if(a&&d)s->overlap_samples++;
    s->t++;
    if(a&&d)s->stage=s->caller.m.stage>s->answer.m.stage?s->caller.m.stage:s->answer.m.stage;
    else if(a)s->stage=s->caller.m.stage;
    else if(d)s->stage=s->answer.m.stage;
    else if(s->t>s->end-MS(CALL_TAIL_MS))s->stage=CONNECTED;
    if(s->t>s->caller.e[1].end){
#ifdef GBA_NEGOTIATE
        if(s->t<=s->v8_end)negotiate(s,*left,*right);
        else if(s->v8_result==1){
            /* Later receive states cannot revisit earlier stages in this
             * call. Skip completed receivers instead of testing every
             * previous phase on every audio sample. */
            if(s->data_active&&s->data_mask==1&&s->data.mode&&s->t<=s->answer.e[20].end){
                data_rx_push(&s->data,(s->mute&2)?0:s->answer.m.line_value);
                if(s->data.failed){s->data_failed=s->data.failed;s->end=s->t;s->stage=DONE;}
            }else if(s->down_mask==15){
                if(s->cp_mask!=7&&s->t>s->caller.e[19].start)receive_cp(s,*left);
                if(s->cp_failed)return;
                if((!s->p4_active||s->p4.mask!=63)&&s->p4_index<7&&s->t>s->answer.e[13].start)
                    receive_p4(s,*right);
                if(s->cp_mask==7&&!s->p4.failed&&s->p4_active&&(s->p4.mask&31)==31&&s->data_mask!=3&&s->t>s->answer.e[19].start)receive_data(s);
            }else if(s->sync_index==2&&s->primary_mask==3){
                if(s->down_index<4&&s->t>s->answer.e[9].start)receive_down(s,*right);
                if(s->down_mask==7&&s->down_index==4){
                    const call_event_t *e=&s->answer.e[12];
                    if(s->t>e->start&&s->t<=e->end){
                        dil_rx_push(&s->dil,(s->mute&2)?0:*right);
                        if(s->t==e->end){
                            if(s->dil.symbols==dil_profiles[dil_selection].samples&&s->dil.good==dil_profiles[dil_selection].segments&&!s->dil.bad)s->down_mask|=8;
                            else{s->down_failed=4;s->end=s->t;s->stage=DONE;}
                        }
                    }
                }
            }else{
                if(s->info_mask!=15)receive_info(s,*left,*right);
                if(!s->info_failed&&s->probe_index<4&&s->t>s->caller.e[7].start)receive_probe(s,*left,*right);
                if(s->info_mask==15&&s->probe_index==4&&s->sync_index<2&&(s->sync_index==0||s->ja_frames!=0)&&s->t>(s->sync_index?s->answer.e[7].start:s->caller.e[10].start))receive_sync(s,*left,*right);
                if(!s->sync_failed&&s->sync_index==1&&s->primary_mask!=3&&s->t>s->caller.e[12].start)receive_primary(s,*left);
                if(!s->primary_failed&&s->sync_index==1&&s->primary_mask==3&&s->ja_frames==0&&s->t>s->caller.e[14].start)receive_ja(s,*left);
            }
        }
#else
        if(s->stage<=CJ||s->stage==CI){
            v21_rx_push(&s->rx_low,*left);v21_rx_push(&s->rx_high,*right);
        }
#endif
    }
#ifdef GBA_NEGOTIATE
    if(s->cp_mask==7&&s->stage!=DONE&&a&&(s->caller.m.stage==UP_B1||s->caller.m.stage==UP_DATA))
        receive_up_qam(s);
    if(s->stage==UP_DATA&&s->caller.m.stage==UP_DATA&&s->answer.m.stage==DATA&&
       s->data_active&&s->data_mask==1&&s->data.mode&&s->up_qam_active){
        uint32_t a=s->caller.e[24].end,b=s->answer.e[20].end;
        s->fast_end=a<b?a:b;
    }
stats: ;
#endif
#if !defined(__arm__) || defined(__APPLE__)
    s->source_symbols=s->answer.m.source_symbols;s->source_crc=s->answer.m.source_crc;
    s->up_symbols=s->caller.m.up_symbols;s->up_crc=s->caller.m.up_crc;
    s->dil_crc=s->answer.m.dil_crc;
#endif
}
