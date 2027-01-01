/* Closed-loop controller probes. Inputs are muted only at a receiver, not
 * at the source. Check that each missing V.8 message actually blocks its
 * downstream state transition, then delay CI to shift the whole call. */
#include "demo.h"
#include <stdio.h>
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
        int8_t x,y;demo_next(s,&x,&y);
    }
}
int main(void)
{
    demo_t normal,s;run(&normal,0);
    if(normal.v8_result!=1 || normal.rx_low.ci!=4 || normal.rx_low.cm<2 ||
       normal.rx_high.jm<2 || normal.rx_low.cj!=1 || !normal.source_symbols)return 1;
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
    return 0;
}
