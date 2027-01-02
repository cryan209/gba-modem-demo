/* Test the optimized private TX kernels against a bit-by-bit independent
 * source. Actual ARM/full-call audio and symbol CRCs are tested separately. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "modem_tones.c"
static uint32_t rnd=0xe0d27aa1;
static uint32_t random32(void){rnd=rnd*1664525u+1013904223u;return rnd;}
static unsigned reverse23(unsigned x){unsigned v=0;for(unsigned i=0;i<23;i++){v=(v<<1)|(x&1);x>>=1;}return v;}
static unsigned slow_scramble(unsigned *reg,unsigned b)
{
    unsigned q=(b^(*reg>>22)^(*reg>>17))&1;
    *reg=((*reg<<1)|q)&0x7fffff;
    return q;
}
static unsigned slow_bit(unsigned stage,unsigned *msg_pos,unsigned *flag_pos)
{
    if(stage==MP||stage==MPA){
        unsigned b=(stage==MP?MP_BITS:MPA_BITS)[*msg_pos];
        if(++*msg_pos==MP_BITS_N)*msg_pos=0;
        return b;
    }
    if(stage==DATA){unsigned b=(0x7e>>(*flag_pos&7))&1;
#ifdef GBA_NEGOTIATE
        if(*flag_pos<DATA_PAYLOAD_BITS){b=(data_payload[*flag_pos/6]>>(*flag_pos%6))&1;if(*flag_pos%6==5)(*msg_pos)++;}
#endif
        (*flag_pos)++;return b;}
    return stage!=ED;
}
static void slow_frame(modem_tones_t *s)
{
    unsigned k=(s->stage==DATA||s->stage==B1D)?6:1;
    for(unsigned i=0;i<6;i++){
        s->sign^=slow_scramble(&s->scrambler,slow_bit(s->stage,&s->msg_pos,&s->flag_pos));
        s->dframe[i]=s->sign?128:0;
    }
    for(unsigned i=0;i<6;i++){
        unsigned j=0;
        for(unsigned b=0;b<k;b++)j|=slow_scramble(&s->scrambler,slow_bit(s->stage,&s->msg_pos,&s->flag_pos))<<b;
        unsigned u=k==6?88-j:j?72:88;
        s->dframe[i]|=127-u;
    }
    s->dframe_pos=0;
}
int main(void)
{
    for(unsigned code=0;code<256;code++){
        unsigned u=127-(code&127);
        int magnitude=(((u&15)*8+132)<<(u>>4))-132;
        assert(ulaw_linear[code]==((code&128)?magnitude:-magnitude));
    }
    puts("All 256 G.711 mu-law codewords: exact signed lookup values");
    /* Original scalar oscillator arithmetic, independently covering
     * both full L1/L2 intervals and many complete periods. */
    const unsigned freq[21]={150,300,450,600,750,1050,1350,1500,1650,1950,2100,2250,2550,2700,2850,3000,3150,3300,3450,3600,3750};
    const unsigned neg[21]={0,1,0,0,0,0,0,0,1,0,0,1,0,1,0,1,1,1,1,0,0};
    for(unsigned mode=0;mode<2;mode++){
        uint32_t ph[21],step[21];unsigned rate=mode?8000:8192;
        for(unsigned k=0;k<21;k++){
            ph[k]=neg[k]?0x80000000u:0;
            step[k]=(uint32_t)(((uint64_t)freq[k]*4294967296ull+rate/2)/rate);
        }
        for(unsigned n=0;n<20000;n++){
            int sum=0;for(unsigned k=0;k<21;k++)sum+=wave(&ph[k],step[k]);
            assert(sum==(mode?(n?digital_probe_sum[n%160]:DIGITAL_PROBE_FIRST):analog_probe_sum[n&4095]));
        }
    }
    puts("40000 scalar oscillator-bank samples exactly match both probe lookups");
    for(unsigned phase=0;phase<64;phase++)for(unsigned g=0;g<3;g++)for(unsigned a=0;a<64;a++){
        int32_t sum=0;
        for(unsigned k=0;k<3;k++){
            int v=(int[]){0,16383,-16383,0}[(a>>(2*k))&3];
            sum+=v*rrc_cc[phase][g*3+k];
        }
        assert(info_fir[phase][g][a]==sum);
    }
    puts("12288 exact INFO ternary partial sums");
    modem_tones_t fast={0},slow={0};
    for(unsigned phase=0;phase<64;phase++){
        for(unsigned group=0;group<3;group++)for(unsigned pattern=0;pattern<128;pattern++){
            int32_t sum=0;
            for(unsigned k=0;k<7;k++)sum+=((pattern>>k)&1?11585:-11585)*rrc_primary[phase][7*group+k];
            assert(qpsk_fir[phase][group][pattern]==sum);
        }
        for(unsigned n=0;n<4096;n++){
            fast.qpsk_i=random32()&0x1fffff;fast.qpsk_q=random32()&0x1fffff;
            qpsk_restore(&fast);
            int32_t i=0,q=0;
            for(unsigned k=0;k<21;k++){
                assert(fast.hist.iq[k][0]==((fast.qpsk_i>>k)&1?11585:-11585));
                assert(fast.hist.iq[k][1]==((fast.qpsk_q>>k)&1?11585:-11585));
                i+=fast.hist.iq[k][0]*rrc_primary[phase][k];q+=fast.hist.iq[k][1]*rrc_primary[phase][k];
            }
            assert(qpsk_sum(qpsk_fir[phase],fast.qpsk_i)==i&&qpsk_sum(qpsk_fir[phase],fast.qpsk_q)==q);
        }
    }
    puts("24576 exact seven-tap partial sums; 262144 randomized complex histories match the scalar FIR and reconstruct exactly");

    for(unsigned i=0;i<4096;i++){
        unsigned seed=random32()&0x7fffff;
        for(unsigned b=0;b<64;b++){
            fast.scrambler=reverse23(seed);unsigned reg=seed,out=0;
            for(unsigned n=0;n<6;n++)out|=slow_scramble(&reg,(b>>n)&1)<<n;
            assert(gpc6(&fast,b)==out&&fast.scrambler==reverse23(reg));
        }
    }
    const unsigned modes[]={TRN2D,MP,MPA,ED,B1D,DATA};
    for(unsigned i=0;i<16384;i++){
        for(unsigned st=0;st<sizeof modes/sizeof *modes;st++){
            fast.stage=modes[st];fast.scrambler=random32()&0x7fffff;fast.sign=random32()>>31;
            fast.msg_pos=6*(random32()%(MP_BITS_N/6));fast.flag_pos=6*(random32()%(DATA_PAYLOAD_BITS/6-7));if(fast.stage==DATA)fast.msg_pos=fast.flag_pos/6;
            slow=fast;slow.scrambler=reverse23(fast.scrambler);
            map_frame(&fast);slow_frame(&slow);
            assert(fast.scrambler==reverse23(slow.scrambler)&&fast.sign==slow.sign&&
                   fast.msg_pos==slow.msg_pos&&fast.flag_pos==slow.flag_pos&&
                   !memcmp(fast.dframe,slow.dframe,6)&&fast.dframe_pos==slow.dframe_pos);
        }
    }
    for(unsigned i=0;i<32768;i++){
        fast.stage=DATA;fast.scrambler=random32()&0x7fffff;fast.sign=random32()>>31;
        fast.flag_pos=6*(random32()%(DATA_PAYLOAD_BITS/6-7));fast.msg_pos=fast.flag_pos/6;fast.dframe_pos=6;
        slow=fast;map_frame(&slow);
        for(unsigned k=0;k<6;k++)assert(live_data_code(&fast)==slow.dframe[k]);
        assert(fast.scrambler==slow.scrambler&&fast.sign==slow.sign&&fast.flag_pos==slow.flag_pos&&fast.msg_pos==slow.msg_pos);
    }
    puts("32768 streaming DATA frames / 196608 actual codewords equal whole-frame mapping");
    puts("262144 randomized six-bit GPC groups; 98304 mapper frames / 589824 codewords match scalar reference");
    return 0;
}
