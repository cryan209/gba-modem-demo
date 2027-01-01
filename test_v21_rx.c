/* Independent floating point signal source for the fixed-point receiver:
 * varied payloads, oscillator initial phase, amplitude, sample onset,
 * small noise and both V.21 channels. No modem_tones dependency. */
#include "v21_rx.h"
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

#define RATE 8192
#define TAU 6.2831853071795864769
static uint32_t seed=123456789;
static unsigned rng(void){seed=seed*1664525u+1013904223u;return seed>>16;}
static uint32_t crc(uint32_t h,unsigned b){return (h^b)*16777619u;}
static unsigned make_frame(uint8_t *bits,const uint8_t *bytes,unsigned n,unsigned bad)
{
    unsigned p=0;
    for(unsigned i=0;i<10;i++)bits[p++]=1;
    for(unsigned i=0;i<n;i++){
        bits[p++]=0;
        for(unsigned j=0;j<8;j++)bits[p++]=(bytes[i]>>j)&1;
        bits[p++]=(bad&&i==n-1)?0:1;
    }
    return p;
}
static void simulate(v21_rx_t *rx,const uint8_t *bits,unsigned n,unsigned amp,double phase,unsigned offset,int noise)
{
    for(unsigned i=0;i<offset;i++)v21_rx_push(rx,0);
    double t=0;
    unsigned index=0;
    while(index<n){
        unsigned hz=rx->high?(bits[index]?1650:1850):(bits[index]?980:1180);
        int x=(int)lrint(amp*sin(phase));
        if(noise)x+=(int)(rng()%5)-2;
        v21_rx_push(rx,(int8_t)x);
        phase+=TAU*hz/rx->rate;
        t+=300.0/rx->rate;
        if(t>=1.0){t-=1.0;index++;}
    }
    for(unsigned i=0;i<40;i++)v21_rx_push(rx,0);
}
int main(int argc,char **argv)
{
    /* Optional offline validation against captured 8192 Hz signed PCM. */
    if(argc==3){
        for(unsigned ch=0;ch<2;ch++){
            FILE *f=fopen(argv[ch+1],"rb");if(!f)return 4;
            v21_rx_t rx;v21_rx_init(&rx,ch);int x;
            while((x=fgetc(f))!=EOF)v21_rx_push(&rx,(int8_t)x);
            fclose(f);
            printf("%u %u %08x %u %08x %u %u %u %u\n",ch,rx.bit_count,rx.bit_crc,
                   rx.byte_count,rx.byte_crc,rx.ci,rx.cm,rx.jm,rx.cj);
        }
        return 0;
    }
    if(argc!=1)return 5;
    unsigned cases=0;
    for(unsigned high=0;high<2;high++)
        for(unsigned amp=24;amp<=110;amp+=43)
            for(unsigned ph=0;ph<32;ph++){
                v21_rx_t rx;
                uint8_t bytes[8]={0xe0},bits[90];
                for(unsigned i=1;i<8;i++)bytes[i]=(uint8_t)rng();
                unsigned n=make_frame(bits,bytes,8,0);
                v21_rx_init(&rx,high);
                simulate(&rx,bits,n,amp,TAU*ph/32,rng()%41,1);
                uint32_t bitcrc=2166136261u,bytecrc=2166136261u;
                for(unsigned i=0;i<n;i++)bitcrc=crc(bitcrc,bits[i]);
                for(unsigned i=0;i<8;i++)bytecrc=crc(bytecrc,bytes[i]);
                if(rx.bit_count!=n||rx.bit_crc!=bitcrc||rx.byte_count!=8||rx.byte_crc!=bytecrc||
                   (high?rx.jm:rx.cm)!=1){
                    fprintf(stderr,"case %u ch%u amp %u phase %u: bits %u/%u %08x/%08x bytes %u %08x/%08x\n",
                        cases,high,amp,ph,rx.bit_count,n,rx.bit_crc,bitcrc,rx.byte_count,rx.byte_crc,bytecrc);
                    return 1;
                }
                cases++;
            }
    /* Invalid stop bit must not be promoted to a valid menu. */
    for(unsigned high=0;high<2;high++){
        v21_rx_t rx;uint8_t bytes[8]={0xe0,0x12,0x34,0x56,0x78,0x9a,0xbc,0xde},bits[90];
        unsigned n=make_frame(bits,bytes,8,1);
        v21_rx_init(&rx,high);simulate(&rx,bits,n,65,.7,11,0);
        if(rx.ci||rx.cm||rx.jm||rx.cj||rx.byte_count)return 2;
        /* Out-of-band ANSam-style tone cannot become a V.21 menu. */
        v21_rx_init(&rx,high);
        for(unsigned i=0;i<8192;i++)v21_rx_push(&rx,(int8_t)lrint(65*sin(TAU*2100*i/RATE)));
        if(rx.ci||rx.cm||rx.jm||rx.cj||rx.byte_count)return 3;
    }
    /* Capability/role and two identical menus are checked on actual
     * recovered arbitrary PCM input, not on the transmit fixture. */
    for(unsigned high=0;high<2;high++){
        v21_rx_t rx;
        uint8_t menu[8]={0xe0,0xc1,0x65,0x10,0x10,0x2a,high?0x47:0x27,0x8d},bits[90];
        unsigned n=make_frame(bits,menu,8,0);
        v21_rx_init(&rx,high);
        simulate(&rx,bits,n,65,.5,4,0);
        if(v21_v90_offer(&rx,high?2:1))return 6; /* one menu insufficient */
        simulate(&rx,bits,n,65,.9,5,0);
        if(!v21_v90_offer(&rx,high?2:1)||v21_v90_offer(&rx,high?1:2))return 7;
        menu[2]&=~0x20; /* omit V.90 */
        n=make_frame(bits,menu,8,0);
        simulate(&rx,bits,n,65,1.0,10,0);simulate(&rx,bits,n,65,1.1,11,0);
        if(rx.menu_matches<2||v21_v90_offer(&rx,high?2:1))return 8;
    }
    for(unsigned tone=0;tone<4;tone++){
        unsigned hz=(const unsigned[]){2100,1650,1850,980}[tone];
        answer_tone_rx_t rx;answer_tone_init(&rx);
        for(unsigned i=0;i<1024;i++)answer_tone_push(&rx,(int8_t)lrint(65*sin(TAU*hz*i/RATE)));
        if(rx.detected!=(tone==0))return 9;
    }
    /* Six-byte V.32bis offers at native 8 kHz, both independent tones.
     * Reject mismatched capabilities and a single menu. */
    unsigned v32cases=0;
    for(unsigned high=0;high<2;high++)
        for(unsigned amp=24;amp<=110;amp+=43)
            for(unsigned ph=0;ph<16;ph++){
                v21_rx_t rx;
                uint8_t menu[6]={0xe0,0xc1,0x05,0x13,0x10,0x2a},bits[70];
                unsigned n=make_frame(bits,menu,6,0);
                v21_rx_init_profile(&rx,high,8000,6);
                simulate(&rx,bits,n,amp,TAU*ph/16,rng()%41,1);
                if(v21_v32bis_offer(&rx))return 10;
                simulate(&rx,bits,n,amp,TAU*ph/16,rng()%41,1);
                if(!v21_v32bis_offer(&rx)||v21_v90_offer(&rx,1)||rx.byte_count!=12)return 11;
                menu[3]^=1;n=make_frame(bits,menu,6,0);
                simulate(&rx,bits,n,amp,TAU*ph/16,rng()%41,1);
                simulate(&rx,bits,n,amp,TAU*ph/16,rng()%41,1);
                if(rx.menu_matches<2||v21_v32bis_offer(&rx))return 12;
                v32cases++;
            }
    printf("V.32bis 8000 Hz independent six-byte menu/negative tests: %u PASS\n",v32cases);
    printf("V.21 capability, matching-menu, PCM role, and answer-tone controls PASS\n");
    printf("V.21 RX independent synthesized input: %u randomized payload/phase/amplitude cases and four negative controls PASS\n",cases);
    return 0;
}
