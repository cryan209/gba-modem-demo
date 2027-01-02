#include "up_payload_expect.h"
#include "up_payload_source.h"
#include "up_qam_rx.h"
#include "modem_tones.h"
#include "protocol_fixture.h"
#include "rrc_tables.h"
#include "up_varied.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#define PI 3.14159265358979323846
static uint32_t rng=0x985abcde;
static unsigned rnd(void){rng=rng*1664525u+1013904223u;return rng;}
static const int16_t levels[20]={596,1789,2982,4175,5368,6561,7754,8947,10140,11333,12526,13719,14912,16105,17298,18491,19684,20876,22069,23262};
/* Independent scalar complex FIR transmitter, new arbitrary QAM points,
 * different carrier origins/gains; the receiver is never given these
 * data symbols. The all-ones B1 training vector is shared by design. */
static void varied(unsigned trial,unsigned fault,unsigned mapped){
    enum {DATA_N=1024};
    int16_t data[DATA_N][2];
    for(unsigned k=0;k<DATA_N;k++)for(unsigned j=0;j<2;j++){
        unsigned a=rnd()>>16;data[k][j]=mapped?varied_up[trial][k][j]:(a&32)?levels[a%20]:-levels[a%20];
    }
    int16_t hist[21][2]={{0}};
    up_qam_rx_t r;up_qam_init(&r);
    unsigned clock=RATE,idx=0,n=0;
    double amp=.62+.012*(trial%8),phi=trial*.413;
    for(unsigned stage=0;stage<2;stage++){
        if(stage)up_qam_data(&r);
        clock=RATE;idx=0;
        unsigned count=stage?(mapped?DATA_N:512):UP_B1_N;
        for(unsigned t=0;t<(count*64+24)/25;t++,n++){
            if(clock>=RATE){
                clock-=RATE;assert(idx<count);
                for(unsigned k=20;k;k--){hist[k][0]=hist[k-1][0];hist[k][1]=hist[k-1][1];}
                hist[0][0]=stage?data[idx][0]:UP_B1_IQ[idx][0];
                hist[0][1]=stage?data[idx][1]:UP_B1_IQ[idx][1];idx++;
            }
            double i=0,q=0;const int16_t *f=rrc_primary[clock>>7];
            for(unsigned k=0;k<21;k++){i+=hist[k][0]*f[k]/16384.0;q+=hist[k][1]*f[k]/16384.0;}
            double th=phi+n*2*PI*1828.571428571/RATE;
            int sample=(int)lrint(amp*(i*cos(th)-q*sin(th))/2)+(int)(rnd()%5)-2;
            if((fault==1&&!stage)||(fault==2&&stage))sample=0;
            up_qam_push(&r,sample);
            clock+=3200;
        }
    }
    if(!fault){
        uint32_t hash=2166136261u;
        for(unsigned k=0;k<r.good+r.bad;k++)for(unsigned j=0;j<2;j++)hash=(hash^(uint16_t)data[k][j])*16777619u;
        if(r.hash!=hash||r.bad||r.b1_bad||r.failed)fprintf(stderr,"varied trial %u: B1 %u/%u data %u/%u hash %08x/%08x fail %u\n",trial,r.b1_good,r.b1_bad,r.good,r.bad,r.hash,hash,r.failed);
        assert(r.b1_good==26&&!r.b1_bad&&!r.bad&&!r.failed&&r.good==(mapped?1011:499)&&r.hash==hash);
        if(mapped){
            uint32_t input=0x98765432u+trial,hash=2166136261u;
            for(unsigned n=0;n<r.bits.bytes;n++){input=input*1664525u+1013904223u;hash=(hash^(input>>24))*16777619u;}
            assert(r.bits.frames==126&&r.bits.bytes==1228&&!r.bits.bad&&!r.bits.trellis_bad&&r.bits.hash==hash);
        }
    }else assert(r.failed||r.b1_bad);
}
static unsigned axis_index(int x){
    unsigned a=x<0?-x:x,k=(a*55u)>>16;
    return x<0?19-k:20+k;
}
static void reject_mapping(void){
    up_bits_t r;up_bits_init(&r);
    /* First even symbol is valid, but rotating the odd symbol 90 degrees
     * changes its required parity: hard trellis must reject the frame. */
    for(unsigned k=0;k<8;k++){
        int i=varied_up[0][k][0],q=varied_up[0][k][1];
        if(k==1){int tmp=i;i=q;q=-tmp;}
        up_bits_symbol(&r,axis_index(i),axis_index(q));
    }
    assert(r.trellis_bad==1&&!r.bytes&&!r.frames);
    up_bits_init(&r);
    for(unsigned k=0;k<8;k++){
        if(k==0)up_bits_symbol(&r,0,0);
        else up_bits_symbol(&r,axis_index(varied_up[0][k][0]),axis_index(varied_up[0][k][1]));
    }
    assert(r.bad==1&&!r.bytes&&!r.frames);
}
static void check_hdlc(void){
    for(unsigned shift=0;shift<8;shift++)for(unsigned corrupt=0;corrupt<2;corrupt++){
        up_hdlc_t h;up_hdlc_init(&h);
        unsigned v=0,n=shift;
        for(unsigned k=0;k<sizeof up_source;k++){
            unsigned b=up_source[k];
            if(corrupt&&k==4)b^=1; /* first data byte, not flag */
            v|=b<<n;
            up_hdlc_byte(&h,v&255);v>>=8;
        }
        up_hdlc_byte(&h,v);
        assert(h.frames==UP_PAYLOAD_FRAMES-corrupt);
        assert(h.bytes==UP_PAYLOAD_BYTES-corrupt*256);
        assert(h.bad==corrupt);
        if(!corrupt)assert(h.hash==UP_PAYLOAD_HASH);
    }
    puts("HDLC: eight octet alignments, corrupt frame rejected and next frame recovered");
}
static void check_wide_gpa(void){
    uint32_t seed=0xc1a293bd;
    for(unsigned n=1;n<=23;n++){
        for(unsigned trial=0;trial<2048;trial++){
            seed=seed*1664525u+1013904223u;uint32_t a=seed&0x7fffff,b=a;
            seed=seed*1664525u+1013904223u;uint32_t x=seed,expected=0;
            for(unsigned k=0;k<n;k++){
                unsigned bit=(x>>k)&1;
                expected|=(bit^(b&1)^((b>>18)&1))<<k;
                b=(b>>1)|(bit<<22);
            }
            assert(up_gpa_field(&a,x,n)==expected&&a==b);
        }
    }
    puts("47104 randomized 1..23-bit GPA fields match scalar bit-by-bit decode");
}
static void check_phase_cursor(void){
    /* Verify the integer sample/phase recurrence used by ARM against
       the original division-based clock for both B1 and data origins. */
    for(unsigned origin=0;origin<=328;origin+=328){
        unsigned q=origin*25+865,p=((origin+35)<<5)|10;
        for(unsigned k=0;k<6400;k++){
            unsigned n=(q+24)/25,frac=n*25-q;
            assert((p>>5)==n&&(p&31)==frac);
            q+=64;p+=(p&31)<14?107:50;
        }
    }
    puts("12800 exact rational receiver sample/phase cursor steps");
}
static void check_flags(void){
    /* All possible queued words and every number of available flag offsets. */
    for(unsigned span=1;span<=8;span++)
        for(unsigned x=0;x<(1u<<(span+7));x++){
            unsigned expected=0;
            for(unsigned k=0;k<span;k++)if(((x>>k)&255)==126)expected|=1u<<k;
            assert(up_hdlc_flag_mask(x,span)==expected);
        }
    puts("65280 exhaustive HDLC flag masks match scalar detection");
}
int main(void){
    check_flags();
    check_phase_cursor();
    check_wide_gpa();
    check_hdlc();
    reject_mapping();
    modem_tones_t s={0};up_qam_rx_t r;tones_reset(&s);tones_enter(&s,DONE);tones_enter(&s,UP_E);
    for(unsigned k=0;k<stage_samples[UP_E];k++)tones_render(&s);
    up_qam_init(&r);
    unsigned stages[]={UP_B1,UP_DATA};
    for(unsigned j=0;j<2;j++){
        tones_enter(&s,stages[j]);if(j)up_qam_data(&r);
        for(unsigned k=0;k<stage_samples[stages[j]];k++){tones_render(&s);up_qam_push(&r,s.line_value);}
    }
    fprintf(stderr,"actual B1 %u/%u QAM %u/%u hash %08x fail %u raw %u/%u/%u/%u %08x HDLC %u/%u/%u %08x\n",r.b1_good,r.b1_bad,r.good,r.bad,r.hash,r.failed,r.bits.frames,r.bits.bytes,r.bits.bad,r.bits.trellis_bad,r.bits.hash,r.bits.hdlc.frames,r.bits.hdlc.bytes,r.bits.hdlc.bad,r.bits.hdlc.hash);
    assert(r.b1_good==26&&!r.b1_bad&&r.good==6387&&!r.bad&&!r.failed&&r.hash==UP_IQ_HASH);
    assert(r.bits.frames==798&&r.bits.bytes==7780&&r.bits.flags==UP_RAW_FLAGS&&!r.bits.bad&&!r.bits.trellis_bad&&r.bits.hash==UP_RAW_HASH);
    assert(r.bits.hdlc.frames==UP_PAYLOAD_FRAMES&&r.bits.hdlc.bytes==UP_PAYLOAD_BYTES&&!r.bits.hdlc.bad&&r.bits.hdlc.hash==UP_PAYLOAD_HASH);
    puts("Recovered 7168 FCS-valid upstream payload bytes from 28 HDLC frames");
    puts("Native live fixed-point waveform: 26 held-out B1 and 6387 data constellation points exact");
    for(unsigned t=0;t<16;t++)for(unsigned f=0;f<3;f++)varied(t,f,0);
    for(unsigned t=0;t<4;t++)varied(t,0,1);
    puts("4 independent native V.34 payloads: 4912 decoded pseudorandom bytes exact");
    puts("16 independent arbitrary QAM transmissions: 7984 exact data symbols, 32 mute controls");
}
