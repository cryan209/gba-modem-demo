#include "up_payload_expect.h"
/* Closed-loop controller probes. Inputs are muted only at a receiver, not
 * at the source. Check that each missing V.8 message actually blocks its
 * downstream state transition, then delay CI to shift the whole call. */
#include "demo.h"
#include "dil_profiles.h"
#include <stdio.h>
#include <assert.h>
static void run(demo_t *s,unsigned fault)
{
    demo_reset(s);
    while(s->stage!=DONE){
        if(fault==1)s->mute=1; /* no CI */
        if(fault==2)s->mute=2; /* no answer tone */
        if(fault==3 && s->answer_v8>=1)s->mute=1; /* no CM */
        if(fault==4 && s->caller_v8>=1)s->mute=2; /* no JM */
        if(fault==5 && s->caller_v8>=2)s->mute=1; /* no CJ */
        if(fault==6)s->mute=s->t<s->caller.e[2].start+MS(100);
        if(fault>=7 && fault<11){
            unsigned n=fault-7;
            if(s->v8_result==1){
                const call_event_t *e[]={&s->caller.e[5],&s->answer.e[2],&s->caller.e[9],&s->answer.e[6]};
                s->mute=(s->t>=e[n]->start&&s->t<e[n]->end)?(1u<<(n&1)):0;
            }
        }
        if(fault>=11&&fault<15&&s->v8_result==1){
            unsigned n=fault-11;
            const call_event_t *e[]={&s->caller.e[7],&s->caller.e[8],&s->answer.e[4],&s->answer.e[5]};
            s->mute=(s->t>=e[n]->start&&s->t<e[n]->end)?(n<2?1:2):0;
        }
        if(fault>=15&&fault<19&&s->v8_result==1){
            unsigned n=fault-15;
            const call_event_t *e[]={&s->caller.e[10],&s->caller.e[11],&s->answer.e[7],&s->answer.e[8]};
            s->mute=(s->t>=e[n]->start&&s->t<e[n]->end)?(n<2?1:2):0;
        }
        if(fault>=19&&fault<21&&s->v8_result==1){
            unsigned n=fault-19;
            const call_event_t *e=&s->caller.e[12+n];
            s->mute=(s->t>=e->start&&s->t<e->end)?1:0;
        }
        if(fault>=21&&fault<25&&s->v8_result==1){
            unsigned n=fault-21;
            const call_event_t *e=&s->answer.e[9+n];
            s->mute=(s->t>=e->start+(n?4:0)&&s->t<e->end)?2:0;
        }
        if(fault>=25&&fault<33&&s->v8_result==1){
            unsigned n=fault-25;
            const call_event_t *e=&s->answer.e[13+n];
            s->mute=(s->t>=e->start+4&&s->t<e->end)?2:0;
        }
        if(fault==33&&s->v8_result==1){
            const call_event_t *e=&s->caller.e[14];s->mute=(s->t>=e->start+4&&s->t<e->end)?1:0;
        }
        if(fault>=34&&fault<=36&&s->v8_result==1){
            const call_event_t *e=&s->caller.e[19+fault-34];
            s->mute=(s->t>=e->start+4&&s->t<e->end)?1:0;
        }
        if(fault>=37&&fault<=38&&s->v8_result==1){
            const call_event_t *e=&s->caller.e[23+fault-37];
            s->mute=(s->t>=e->start+4&&s->t<e->end)?1:0;
        }
        int8_t x,y;demo_next(s,&x,&y);
    }
}
/* Exercise the optimized stable DATA path against the original phase
 * dispatcher at every sample. Neither peer shares TX/RX signal state. */
static void compare_data_dispatch(void){
    demo_t fast,slow;
    demo_reset(&fast);demo_reset(&slow);
    unsigned bypass=0;
    while(fast.stage!=DONE){
        assert(slow.stage!=DONE);
        if(fast.t<fast.fast_end)bypass++;
        slow.fast_end=0; /* use the full dispatcher for every sample */
        int8_t fl,fr,sl,sr;
        demo_next(&fast,&fl,&fr);demo_next(&slow,&sl,&sr);
        assert(fl==sl&&fr==sr&&fast.t==slow.t&&fast.stage==slow.stage);
        assert(fast.source_crc==slow.source_crc&&fast.up_crc==slow.up_crc);
    }
    assert(slow.stage==DONE&&bypass>15000);
    assert(fast.data.byte_hash==slow.data.byte_hash&&fast.data.bytes==slow.data.bytes);
    assert(fast.up_qam.bits.hash==slow.up_qam.bits.hash&&fast.up_qam.bits.hdlc.hash==slow.up_qam.bits.hdlc.hash);
    printf("Stable DATA dispatch: %u bypassed samples, both complete calls byte-identical\n",bypass);
}
int main(void)
{
    compare_data_dispatch();
    demo_t normal,s;run(&normal,0);
    printf("Ja frames %u fail %u hash %08x primary fail %u\n",normal.ja_frames,normal.ja_bad,normal.ja_hash,normal.primary_failed);
    printf("P4 %x fail %u ri %u bar %u trn %u/%u MP %u/%u drn %u mask %x\n",normal.p4.mask,normal.p4.failed,normal.p4.ri_good,normal.p4.bar_good,normal.p4.trn_good,normal.p4.trn_bad,normal.p4.mp_frames,normal.p4.mpa_frames,normal.p4.drn,normal.p4.rate_mask);
    printf("ED %u/%u, data mask %x failed %u B1 %u/%u symbols %u, data %u bits %u frames %u bytes %u bad %u hash %08x\n",normal.p4.ed_good,normal.p4.ed_bad,normal.data_mask,normal.data_failed,normal.data.b1_good,normal.data.b1_bad,normal.data.symbols,normal.data.data_symbols,normal.data.decoded_bits,normal.data.frames,normal.data.bytes,normal.data.bad_frames,normal.data.byte_hash);
    assert(normal.up_qam.b1_good==26&&!normal.up_qam.b1_bad&&normal.up_qam.good==6387&&!normal.up_qam.bad&&normal.up_qam.hash==UP_IQ_HASH&&!normal.up_qam.failed);
    for(unsigned k=0;k<2;k++){run(&s,37+k);assert(s.up_qam_active&&s.up_qam.failed);printf("Missing upstream %s blocks receiver PASS\n",k?"data":"B1");}
    assert(normal.cp_mask==7&&!normal.cp_failed&&normal.cp_body[0]==0x1fff0010&&normal.cp_body[1]==0x1fff005a&&normal.cp_body[2]==0x1fff805a);
    for(unsigned k=0;k<3;k++){run(&s,34+k);assert(s.cp_failed==k+1&&s.cp_mask==(1u<<k)-1&&!s.data_active);printf("Missing upstream CP %u blocks progression PASS\n",k);}
    if(normal.data_mask!=3||normal.ja_frames!=3||normal.ja_bad||normal.ja_hash!=0x52c3be50u)return 10;
    if(normal.p4.mask!=63||normal.p4.failed||normal.p4.ri_good!=3304||normal.p4.bar_good!=24||normal.p4.trn_good!=8004||normal.p4.trn_bad||normal.p4.mp_frames!=64||normal.p4.mpa_frames!=64||normal.p4.drn!=14||normal.p4.rate_mask!=0x1fff)return 9;
    if(normal.v8_result!=1 || normal.rx_low.ci!=4 || normal.rx_low.cm<2 ||
       normal.down_mask!=15||normal.dil.good!=120||normal.dil.bad||normal.dil.exact!=65||normal.dil.ambiguous!=55||normal.down.trn_good!=20004||normal.down.trn_bad||normal.down.frames!=8||normal.down.frame_bad||normal.down.prime_good!=12||normal.down.prime_bad||normal.primary_mask!=3||normal.pp_good!=200||normal.pp_bad||normal.trn_good!=4000||normal.trn_bad||normal.sync_mask!=15||normal.probe_mask!=15||normal.info_mask!=15 || normal.rx_high.jm<2 || normal.rx_low.cj!=1 || !normal.source_symbols)return 1;
    for(unsigned i=1;i<=5;i++){
        run(&s,i);
        unsigned expect_answer=(i<=1)?0:(i<=3)?1:2;
        unsigned expect_caller=(i<=2)?0:(i<=4)?1:2;
        if(s.v8_result!=2||s.source_symbols||s.up_symbols||
           s.answer_v8!=expect_answer||s.caller_v8!=expect_caller){
            fprintf(stderr,"fault %u: result %u, stages %u/%u, symbols %u/%u\n",i,s.v8_result,s.caller_v8,s.answer_v8,s.source_symbols,s.up_symbols);
            return 2;
        }
        printf("Missing %s: timeout, no phase 2 PASS\n",(const char*[]){"","CI","answer tone","CM","JM","CJ"}[i]);
    }
    run(&s,6);
    if(s.v8_result!=1||s.rx_low.ci!=3||s.answer.e[0].start<=normal.answer.e[0].start||
       s.caller.e[5].start<=normal.caller.e[5].start||s.source_crc!=normal.source_crc||
       s.up_crc!=normal.up_crc||s.source_symbols!=normal.source_symbols)return 3;
    printf("Delayed first CI: ANSam moved %u samples, phase 2 moved %u samples; downstream symbols unchanged PASS\n",
           s.answer.e[0].start-normal.answer.e[0].start,s.caller.e[5].start-normal.caller.e[5].start);
    for(unsigned k=0;k<4;k++){
        run(&s,7+k);
        if(s.v8_result!=1||s.info_failed!=k+1||(s.info_mask&(1u<<k))||s.source_symbols||s.up_symbols)return 4;
        printf("Missing INFO %u: actual receiver blocks phase 3 PASS\n",k);
    }
    printf("All four INFO CRCs accepted in a complete call\n");
    for(unsigned k=0;k<4;k++){
        assert(normal.probes[k].valid);
        run(&s,11+k);
        if(s.probe_failed!=k+1||s.probe_mask!=(1u<<k)-1||s.source_symbols||s.up_symbols)return 5;
        printf("Missing probe %u: spectral gate blocks phase 3 PASS\n",k);
    }
    for(unsigned k=0;k<4;k++){
        run(&s,15+k);
        if(s.sync_failed!=k+1||s.sync_mask!=(1u<<k)-1)return 6;
        printf("Missing sync %u: phase 3 progression blocked PASS\n",k);
    }
    for(unsigned k=0;k<2;k++){
        run(&s,19+k);
        if(s.primary_failed!=k+1||s.primary_mask!=(1u<<k)-1)return 7;
        printf("Missing primary training %u: following stage blocked PASS\n",k);
    }
    printf("PP %u/%u symbols, TRN %u/%u decoded one bits\n",normal.pp_good,normal.pp_bad,normal.trn_good,normal.trn_bad);
    for(unsigned k=0;k<4;k++){
        run(&s,21+k);
        if(s.down_failed!=k+1||s.down_mask!=(1u<<k)-1)return 8;
        printf("Missing downstream training %u: following phase blocked PASS\n",k);
    }
    printf("Downstream TRN %u, Jd %u CRC valid, Jd prime %u zero bits\n",normal.down.trn_good,normal.down.frames,normal.down.prime_good);
    printf("DIL %u good, %u bad, %u exact, %u ambiguous, %u samples, CRC %08x\n",normal.dil.good,normal.dil.bad,normal.dil.exact,normal.dil.ambiguous,normal.dil.symbols,normal.dil.range_crc);
    for(unsigned k=0;k<6;k++){
        run(&s,25+k);
        if(!s.p4_active||s.p4.failed!=k+1||s.p4.mask!=(1u<<k)-1)return 9;
        printf("Missing phase 4 signal %u: following phase blocked PASS\n",k);
    }
    for(unsigned k=0;k<2;k++){
        run(&s,31+k);
        if(!s.data_active||!s.data_failed||s.data_mask!=(k?1:0))return 10;
        printf("Missing B1/data %u: real line receiver blocked PASS\n",k);
    }
    run(&s,33);
    if(s.primary_failed!=3||!s.ja_bad||s.ja_frames||s.sync_mask!=3)return 11;
    puts("Missing Ja: actual primary receiver blocks Sd and DIL PASS");
    dil_selection=3;
    run(&s,0);
    assert(s.ja_frames==1&&!s.ja_bad&&s.down.trn_good==30000&&s.down.frames==13);
    assert(s.dil.good==197&&!s.dil.bad&&s.dil.symbols==13002&&s.dil_crc==0x7afa4c07u);
    assert(s.data_mask==3&&s.data.bytes==12800&&s.data.byte_hash==0x42452ac5u);
    puts("Recovered Courier: exact DIL DS0 CRC, 197 measured segments, 12800 data bytes");
    run(&s,33);assert(s.primary_failed==3&&s.ja_bad&&!s.ja_frames&&s.sync_mask==3);
    run(&s,24);assert(s.down_failed==4&&s.down_mask==7&&s.dil.bad&&!s.p4_active&&!s.data_active);
    puts("Recovered Courier: muted Ja and DIL each block progression PASS");
    dil_selection=4;
    return 0;
}
