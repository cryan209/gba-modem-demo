/* Live fixed-point DDS. V.8 6.3/7.4 framing and V.34 10.1.2
 * probe tones, informed by the corresponding SpanDSP modules.
 * A scripted local peer changes stages; no receiver or negotiated call. */
#include "modem_tones.h"
#ifdef GBA_NEGOTIATE
#define SINE256_LINKAGE
#endif
#include "sine256.h"
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#pragma clang section rodata=".romsymbols"
#endif
#include "protocol_fixture.h"
#ifdef GBA_DUPLEX
#include "up_tx_impl.h"
#include "up_payload_source.h"
#if defined(__arm__) && !defined(__APPLE__)
/* Only one caller/data transmitter on this cartridge. Host instances
 * keep independent state for multi-peer tests. Avoid IWRAM pressure. */
static up_tx_t gba_up_tx __attribute__((section(".ewram")));
#define UP_TX(s) (&gba_up_tx)
#else
#define UP_TX(s) (&(s)->up_tx)
#endif
#endif
#if defined(GBA_NEGOTIATE) || GBA_PROFILE==3
#include "courier_dil_gain.h"
#endif
#ifdef GBA_NEGOTIATE
#include "data_payload.h"
#include "dil_profiles.h"
#include "dil_profiles.inc"
unsigned dil_selection=4;
#endif
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#pragma clang section rodata=""
#endif
#include "rrc_tables.h"
#include "qpsk_fir.h"
#include "probe_lut.h"
#include "info_fir.h"
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
extern uint32_t __training_overlay_start[],__training_overlay_end[],__training_overlay_load[],__late_overlay_end[];
extern uint32_t __up_tx_code_start[],__up_tx_code_end[],__up_rx_code_start[],__up_rx_code_end[];
void up_bits_cache(const uint32_t *p);
static unsigned (*active_tx_tick)(up_tx_t *,const uint8_t *,unsigned)=up_tx_tick;
static void (*active_tx_symbol)(up_tx_t *,unsigned,int16_t *,int16_t *)=up_tx_symbol;
extern const uint32_t up_qam_fir[25][19];
void up_qam_cache(const uint32_t *p);
static const int16_t (*active_rrc)[21]=rrc_primary;
/* 0: training ready, 1: restoring training, 2: copying data tables, 3: data tables ready. */
unsigned tones_overlay_state,tones_overlay_words;
__attribute__((section(".romtext"),noinline)) void tones_overlay_reset(void)
{
    active_rrc=rrc_primary;up_qam_cache(&up_qam_fir[0][0]);
    active_tx_tick=up_tx_tick;active_tx_symbol=up_tx_symbol;up_tx_reset(&gba_up_tx);up_bits_cache(0);
    if(tones_overlay_state){tones_overlay_state=1;tones_overlay_words=0;}
}
__attribute__((section(".romtext"),noinline)) unsigned tones_overlay_code_addr(void){return (unsigned)(uintptr_t)__up_tx_code_start;}
__attribute__((section(".romtext"),noinline)) unsigned tones_overlay_capacity(void)
{
    return (unsigned)(__late_overlay_end-__training_overlay_start);
}
__attribute__((section(".romtext"),noinline)) void tones_overlay_begin_data(void)
{
    if(!tones_overlay_state){tones_overlay_state=2;tones_overlay_words=0;}
}
__attribute__((section(".romtext"),noinline)) void tones_overlay_tick(void)
{
    unsigned capacity=(unsigned)(__training_overlay_end-__training_overlay_start);
    if(tones_overlay_state!=1&&tones_overlay_state!=2)return;
    unsigned restoring=tones_overlay_state==1;
    unsigned coeff_words=sizeof(rrc_primary)/4;
    unsigned fir_words=coeff_words+sizeof(up_qam_fir)/4;
    unsigned tx_words=fir_words+(__up_tx_code_end-__up_tx_code_start);
    unsigned data_words=tx_words+(__up_rx_code_end-__up_rx_code_start);
    unsigned limit=restoring?(unsigned)(__late_overlay_end-__training_overlay_start):data_words;
    if(capacity<data_words){tones_overlay_state=0;return;}
    unsigned p=tones_overlay_words,end=p+8;if(end>limit)end=limit;
    typedef uint32_t alias_word __attribute__((may_alias));
    const alias_word *coeff=(const alias_word*)rrc_primary;

    const alias_word *src;
    if(restoring)src=__training_overlay_load+p;
    else if(p<coeff_words){src=coeff+p;if(end>coeff_words)end=coeff_words;}
    else if(p<fir_words){src=&up_qam_fir[0][0]+p-coeff_words;if(end>fir_words)end=fir_words;}
    else if(p<tx_words){src=__up_tx_code_start+p-fir_words;if(end>tx_words)end=tx_words;}
    else src=__up_rx_code_start+p-tx_words;
    for(;p<end;p++)__training_overlay_start[p]=*src++;
    tones_overlay_words=p;
    if(p==limit){
        if(restoring)tones_overlay_state=0;
        else{
            active_rrc=(const int16_t (*)[21])__training_overlay_start;
            up_qam_cache(__training_overlay_start+coeff_words);
            uintptr_t code=(uintptr_t)(__training_overlay_start+fir_words);
            /* All mapped TX frames are prepared during the earlier phases; keep the mapper in ROM. */
            active_tx_symbol=(void (*)(up_tx_t *,unsigned,int16_t *,int16_t *))(code+(uintptr_t)up_tx_symbol-(uintptr_t)__up_tx_code_start);
            up_bits_cache(__training_overlay_start+tx_words);
            tones_overlay_state=3;
        }
    }
}
#else
#define active_rrc rrc_primary
#define active_tx_tick up_tx_tick
#define active_tx_symbol up_tx_symbol
#endif
#define STEP(hz) ((uint32_t)(hz) << 19) /* 2^32 / 8192 */
#define HALF UINT32_C(0x80000000)
#define PCM_COUNT(n) (((n)*RATE+7999)/8000)
#define Q14(x) ((x) >> 14)
#define SYMBOLS(n,baud) (((n)*RATE+(baud)-1)/(baud))
#define INFO_COUNT(n) SYMBOLS((n)+9,600)
#define UP_COUNT(n) SYMBOLS(n,3200)
#define JA_SYMS (JA_REPS*JA_BITS_N/2)
#define CP_SYMS(n) (8*(n)/2)
#define MP_SAMPLES (MP_REPS*MP_BITS_N/12*6)
#define CPT_SPEAKER UP_COUNT(CP_SYMS(CPT_BITS_N))
#define CPT_DS0 (((CPT_SPEAKER-1)*8000)/RATE+1)
#define RI_LEAD (384u+(6u-CPT_DS0%6u)%6u)
#ifdef GBA_DUPLEX
#define RI_DURATION (RI_LEAD+CPT_DS0)
#define UP_DATA_DURATION UP_COUNT(UP_DATA_N)
#else
#define RI_DURATION RI_LEAD
#define UP_DATA_DURATION 0
#endif
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
#define STAGE_STORAGE __attribute__((section(".romsymbols")))
#else
#define STAGE_STORAGE
#endif
const uint32_t stage_samples[STAGES] STAGE_STORAGE = {
    MS(800),MS(640),MS(1800),MS(2700),MS(900),MS(900),MS(100),
    INFO_COUNT(INFO0A_N),INFO_COUNT(INFO0D_N),MS(240),MS(240),
    MS(160),MS(400),PCM_COUNT(1280),PCM_COUNT(3200),INFO_COUNT(INFO1D_N),INFO_COUNT(INFO1A_N),
    UP_COUNT(128),UP_COUNT(16),UP_COUNT(288),UP_COUNT(2048),UP_COUNT(JA_SYMS),
    PCM_COUNT(384),PCM_COUNT(48),PCM_COUNT(TRN1_SAMPLES),PCM_COUNT(JD_REPS*72),
    UP_COUNT(128),PCM_COUNT(12),UP_COUNT(16),PCM_COUNT(DIL_SAMPLES),
    UP_COUNT(128),UP_COUNT(16),PCM_COUNT(RI_DURATION),CPT_SPEAKER,
    PCM_COUNT(24),PCM_COUNT(TRN2_SAMPLES),PCM_COUNT(MP_SAMPLES),UP_COUNT(CP_SYMS(CP_BITS_N)),
    PCM_COUNT(MP_SAMPLES),UP_COUNT(CP_SYMS(CPA_BITS_N)),UP_COUNT(10),UP_COUNT(UP_B1_N),
    PCM_COUNT(12),PCM_COUNT(288),PCM_COUNT(DATA_SAMPLES),MS(500),
    MS(400),MS(500),MS(75),MS(400),SYMBOLS(BIS_MS_N,300),MS(75),SYMBOLS(BIS_ACK_N,300),MS(500),UP_DATA_DURATION,MS(400),0
};
const char *const stage_name[STAGES] STAGE_STORAGE = {
    "DIAL TONE","DTMF 2900","WAIT ANSWER","V.8 ANSAM","V.21 CM","V.21 JM","V.21 CJ",
    "INFO0A","INFO0D","TONE A","TONE B","L1 PROBE","L2 PROBE","PCM L1","PCM L2","INFO1D","INFO1A",
    "UP S","UP S BAR","UP PP","UP TRN","UP JA","V.90 SD","SD BAR","TRN1D","JD",
    "UP S","JD PRIME","UP S BAR","DIL","UP S","UP S BAR","RI","CP TRAINING",
    "RI BAR","TRN2D","MP","CP","MP PRIME","CP PRIME","UP E","UP B1","ED","B1D","DATA 56K",
    "SIM CONNECT","V.8BIS WAIT","MRE","GAP","ESR","MS","GAP","ACK1","V.8BIS DONE","UP DATA 31K","V.21 CI","DONE"
};
/* V.8 CM/JM preamble + async 8N1 octets, low channel caller / high
 * channel answer. V.90, V.34, LAPM, PCM role, GSTN access. */
static const uint8_t ci[] = {0x00,0xc1};
static const uint8_t cm[] = {0xe0,0xc1,0x65,0x13,0x10,0x2a,0x27,0x0d};
static const uint8_t jm[] = {0xe0,0xc1,0x65,0x10,0x10,0x2a,0x47,0x8d};
static const uint16_t dial_low[] = {697,852,941,941};
static const uint16_t dial_high[] = {1336,1477,1336,1336};
static int wave(uint32_t *phase, uint32_t step)
{
    unsigned idx=*phase>>24;
    *phase+=step;
    return sine256[idx];
}
static void reset_shaper(modem_tones_t *s)
{
    s->symbol_phase=RATE;s->symbol_index=0;
    s->qpsk_i=s->qpsk_q=s->qpsk_run=0;
    for(unsigned i=0;i<21;i++) s->hist.word[i]=0;
}
static unsigned is_info(unsigned stage)
{
    return stage==INFO_A0||stage==INFO_D0||stage==INFO_A1||stage==INFO_D1;
}
static unsigned is_up(unsigned stage)
{
    return (stage>=UP_S&&stage<=UP_JA)||stage==UP_S2||stage==UP_SBAR2
        ||stage==UP_S3||stage==UP_SBAR3||stage==UP_CPT||stage==UP_CP
        ||stage==UP_CPA||stage==UP_E||stage==UP_B1||stage==UP_DATA;
}
static unsigned is_digital(unsigned stage)
{
    return (stage>=SD&&stage<=JD)||stage==JD_PRIME||stage==DIL||
        stage==RI||stage==UP_CPT||stage==RI_BAR||stage==TRN2D||
        stage==MP||stage==MPA||stage==ED||stage==B1D||stage==DATA;
}
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
__attribute__((section(".romtext"),minsize,noinline))
#endif
void tones_enter(modem_tones_t *s,unsigned stage)
{
    unsigned prev=s->stage, prev_slot=s->pcm_slot;
    s->stage=stage;s->pos=0;s->phase2=0;s->am=0;
    s->bit_clock=0;s->bit=0;s->hop=MS(450);
    s->pcm_phase=RATE;s->pcm_slot=0;s->pcm_value=0;s->msg_pos=0;s->dframe_pos=6;
    if(!(is_digital(prev)&&is_digital(stage)))s->pcm_prev1=s->pcm_prev2=0;
    if(stage==UP_CPT&&prev==RI)s->pcm_slot=prev_slot;
    s->dil_sp=s->dil_tp=0;
    if(!(is_up(prev)&&is_up(stage))) {
        s->phase=0;
        reset_shaper(s);
    } else {
        /* Preserve the modulator phase/delay across contiguous primary signals. */
        s->symbol_index=0;s->symbol_phase=RATE;
    }
    if(stage==CM) {
        /* ANSam remains audible briefly while the caller starts CM.
         * Repeat the answerer's phase and modulation clock, not a new tone. */
        s->phase2=MS(2700)*STEP(2100);
        s->am=MS(2700)*STEP(15);
    }
    if(stage==L1||stage==PCM_L1||
       (stage==L2&&prev!=L1&&prev!=L2)||(stage==PCM_L2&&prev!=PCM_L1&&prev!=PCM_L2))s->probe_count=0;
    if(is_info(stage))s->up_diff=0;
    if(stage==TRN1D||stage==TRN2D||stage==B1D) {s->scrambler=0;s->sign=0;}
    if(stage==UP_TRN||stage==UP_CPT) {s->up_scrambler=0;s->up_diff=0;}
    if(stage==DATA)s->flag_pos=0;
#ifdef GBA_DUPLEX
    #if !defined(GBA_NEGOTIATE) || !defined(__arm__) || defined(__APPLE__)
    if(stage==UP_B1)up_tx_reset(UP_TX(s));
#endif
    if(stage==UP_DATA&&prev!=UP_B1){
        up_tx_reset(UP_TX(s));
        while(!UP_TX(s)->prepared)active_tx_tick(UP_TX(s),up_source,sizeof up_source);
    }
#endif
}
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline))
#endif
void tones_reset(modem_tones_t *s) {
    s->source_symbols=0;s->source_crc=UINT32_C(2166136261);
    s->up_symbols=0;s->up_crc=UINT32_C(2166136261);s->stage=DONE;
    s->up_scrambler=0;s->up_diff=0;s->sign=0;s->scrambler=0;
    s->dil_crc=UINT32_C(2166136261);s->pcm_slot=0;
#ifdef GBA_BIS_ONLY
    tones_enter(s,BIS_WAIT);
#else
    tones_enter(s,DIAL);
#endif
}
static unsigned fsk_bit(unsigned bit, const uint8_t *message)
{
    if(!message) {
        /* Three CJ zero octets, 8N1, no ten-mark preamble. */
        return (bit==9 || bit==19 || bit==29) ? 1u : 0u;
    }
    /* 90-bit V.8 repetition: ten mark bits + 8 ten-bit octets.
     * Track bit modulo 90 without expensive division. */
    if(bit<10) return 1;
    bit-=10;
    unsigned byte=0;
    while(bit>=10) { bit-=10; byte++; }
    if(bit==0) return 0;
    if(bit==9) return 1;
    return (message[byte]>>(bit-1))&1u;
}
/* Digital side (§8.4, §8.6): source DS0 generation and independent
 * 8000-to-8192 Hz hold for speaker output. The 6-bit-label data profile
 * and two-magnitude training profile use no spectral shaping (Sr=0). */
static unsigned gpc(modem_tones_t *s,unsigned bit)
{
    unsigned b=bit^((s->scrambler^(s->scrambler>>5))&1u);
    s->scrambler=(s->scrambler>>1)|(b<<22);
    return b;
}
/* Shift register is chronological, oldest bit at bit zero.
 * The chronological six-bit group is LSB-first. GPC feedback taps
 * 23 and 18 are sufficiently far back that all six can be computed
 * in parallel from the old register. */
const uint8_t baud_reverse6[64] GBA_ROM_SYMBOLS={0,32,16,48,8,40,24,56,4,36,20,52,12,44,28,60,2,34,18,50,10,42,26,58,6,38,22,54,14,46,30,62,1,33,17,49,9,41,25,57,5,37,21,53,13,45,29,61,3,35,19,51,11,43,27,59,7,39,23,55,15,47,31,63};
static unsigned gpc6(modem_tones_t *s,unsigned bits)
{
    unsigned reg=s->scrambler;
    unsigned b=bits^((reg^(reg>>5))&63);
    s->scrambler=(reg>>6)|(b<<17);
    return b;
}
_Static_assert(MP_BITS_N%6==0 && MPA_BITS_N==MP_BITS_N,"MP must use complete six-bit groups");
static inline unsigned data_group(modem_tones_t *s){
    unsigned b=(0x7e7e>>(s->flag_pos&7))&63;
#ifdef GBA_NEGOTIATE
    if(s->flag_pos+6<=DATA_PAYLOAD_BITS)b=data_payload[s->msg_pos++];
#endif
    s->flag_pos+=6;return b;
}
static unsigned mapper_group(modem_tones_t *s)
{
    if(s->stage==MP||s->stage==MPA){
        /* Both messages have an integral number of six-bit groups. */
        const uint8_t *p=(s->stage==MP?MP_BITS:MPA_BITS)+s->msg_pos;
        unsigned b=p[0]|p[1]<<1|p[2]<<2|p[3]<<3|p[4]<<4|p[5]<<5;
        s->msg_pos+=6;if(s->msg_pos==MP_BITS_N)s->msg_pos=0;
        return b;
    }
    if(s->stage==DATA)return data_group(s);
    return s->stage==ED?0:63;
}
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__) && defined(__clang__)
#ifdef GBA_AUDIO_DMA
__attribute__((minsize,noinline))
#else
__attribute__((noinline))
#endif
#endif
static void map_frame(modem_tones_t *s)
{
#ifdef GBA_NEGOTIATE
    if(s->stage==B1D||(s->stage==DATA&&s->flag_pos+42<=DATA_PAYLOAD_BITS)){
        static const uint8_t b1[7]={63,63,63,63,63,63,63};
        const uint8_t *p=s->stage==B1D?b1:data_payload+s->msg_pos;
        unsigned reg=s->scrambler,sign=s->sign;
        unsigned diff=p[0]^((reg^(reg>>5))&63);
        reg=(reg>>6)|(diff<<17);
#if defined(__clang__) && defined(__arm__) && !defined(__APPLE__) && !defined(GBA_AUDIO_DMA)
#pragma clang loop unroll(disable)
#endif
        for(unsigned i=0;i<6;i++){
            unsigned q=p[i+1]^((reg^(reg>>5))&63);
            reg=(reg>>6)|(q<<17);
            sign^=(diff>>i)&1;s->dframe[i]=(uint8_t)((sign?128:0)|(39+q));
        }
        s->scrambler=reg;s->sign=sign;if(s->stage==DATA){s->msg_pos+=7;s->flag_pos+=42;}s->dframe_pos=0;
        return;
    }
#endif
    unsigned diff=gpc6(s,mapper_group(s));
    unsigned data=s->stage==B1D||s->stage==DATA;
    unsigned labels=data?0:gpc6(s,mapper_group(s));
#if defined(__clang__) && defined(__arm__) && !defined(__APPLE__) && !defined(GBA_AUDIO_DMA)
#pragma clang loop unroll(disable)
#endif
    for(unsigned i=0;i<6;i++){
        s->sign^=(diff>>i)&1;
        unsigned u=data?88-gpc6(s,mapper_group(s)):((labels>>i)&1?72:88);
        s->dframe[i]=(uint8_t)((s->sign?128:0)|(127-u));
    }
    s->dframe_pos=0;
}
#ifdef GBA_NEGOTIATE
#if defined(__arm__) && !defined(__APPLE__)
__attribute__((noinline))
#endif
static uint8_t dil_alt_code(modem_tones_t *s)
{
            const dil_profile_t *p=&dil_profiles[dil_selection];
            unsigned train=p->train[s->msg_pos],chord=train>>4;
            unsigned u=p->tp[s->dil_tp]?train:p->ref[chord];unsigned positive=p->sp[s->dil_sp];
            if(++s->dil_sp==p->sp_n)s->dil_sp=0;
            if(++s->dil_tp==p->tp_n)s->dil_tp=0;
            if(++s->symbol_index==(p->h[chord]+1u)*6u){
                s->symbol_index=s->dil_sp=s->dil_tp=0;
                if(++s->msg_pos==p->train_n)s->msg_pos=0;
            }
    if(++s->pcm_slot==6)s->pcm_slot=0;
    unsigned code=(127-u)|(positive?128:0);
    return dil_selection==3?courier_dil_gain[code]:code;
}
#endif
/* Smooth the data-mode cost: scramble sign bits once at the frame
 * boundary, then just one six-bit magnitude label per DS0. The wire
 * sequence and GPC history are identical to the whole-frame mapper. */
static inline uint8_t live_data_code(modem_tones_t *s){
    if(s->dframe_pos>=6){
        s->dframe[0]=(uint8_t)gpc6(s,data_group(s));
        s->dframe_pos=0;
    }
    unsigned q=gpc6(s,data_group(s)),pos=s->dframe_pos++;
    s->sign^=(s->dframe[0]>>pos)&1;
    return (uint8_t)((s->sign?128:0)|(39+q));
}
static uint8_t digital_code(modem_tones_t *s)
{
    unsigned u=80,positive=0;
    switch(s->stage) {
    case SD:case SD_BAR:
        u=(s->pcm_slot==1||s->pcm_slot==4)?0:96;
#ifdef GBA_NEGOTIATE
        if(dil_selection==3&&u)u=64;
#elif GBA_PROFILE==3
        if(u)u=64;
#endif
        positive=(s->pcm_slot<3)^(s->stage==SD_BAR);
#ifdef GBA_NEGOTIATE
        if(dil_selection==3&&!u)positive=1;
#elif GBA_PROFILE==3
        if(!u)positive=1;
#endif
        break;
    case TRN1D:
#ifdef GBA_NEGOTIATE
        if(dil_selection==3)u=48;
#elif GBA_PROFILE==3
        u=48;
#endif
        positive=gpc(s,1);s->sign=positive;break;
    case JD:case JD_PRIME: {
#ifdef GBA_NEGOTIATE
        if(dil_selection==3)u=48;
#elif GBA_PROFILE==3
        u=48;
#endif
        unsigned bit=s->stage==JD?JD_BITS[s->msg_pos]:0;
        if(++s->msg_pos==JD_BITS_N)s->msg_pos=0;
        s->sign^=gpc(s,bit);positive=s->sign;break;
    }
    case DIL: {
        #ifdef GBA_NEGOTIATE
        if(dil_selection!=4)return dil_alt_code(s);
#endif
        unsigned segment=s->msg_pos, train=DIL_TRAIN[segment];
        unsigned chord=train>>4;
        u=DIL_TP[s->dil_tp]?train:DIL_REF[chord];
        positive=DIL_SP[s->dil_sp];
        if(++s->dil_sp==DIL_SP_N)s->dil_sp=0;
        if(++s->dil_tp==DIL_TP_N)s->dil_tp=0;
        if(++s->symbol_index==(DIL_H[chord]+1u)*6u){
            s->symbol_index=0;s->dil_sp=s->dil_tp=0;
            if(++s->msg_pos==DIL_TRAIN_N)s->msg_pos=0;
        }
        break;
    }
    case RI:case UP_CPT:case RI_BAR:positive=(s->pcm_slot<3)^(s->stage==RI_BAR);break;
#if !defined(GBA_NEGOTIATE) || !defined(__arm__) || defined(__APPLE__)
    case DATA:return live_data_code(s);
#endif
    default:
        if(s->dframe_pos>=6)map_frame(s);
        return s->dframe[s->dframe_pos++];
    }
    if(++s->pcm_slot==6)s->pcm_slot=0;
    unsigned code=(127-u)|(positive?128:0);
#if GBA_PROFILE==3
    if(s->stage==DIL)code=courier_dil_gain[code];
#endif
    return (uint8_t)code;
}
/* Digital L1/L2: generate the same probe at the actual DS0 clock,
 * compand to G.711 mu-law and convert back for the local speaker.
 * The later digital-stage codeword CRC deliberately starts at Sd. */
static int pcm_probe(modem_tones_t *s)
{
    if(s->pcm_phase>=RATE){
        s->pcm_phase-=RATE;
        int sum=s->probe_count?digital_probe_sum[s->probe_count==160?0:s->probe_count]:DIGITAL_PROBE_FIRST;
        if(++s->probe_count>160)s->probe_count=1;
        int linear=Q14(sum*(s->stage==PCM_L1?768:384));
        unsigned a=(unsigned)(linear<0?-linear:linear)+132;
        if(a>32635)a=32635;
        unsigned segment=0,limit=256;
        while(a>=limit&&segment<7){limit<<=1;segment++;}
        unsigned u=(segment<<4)|((a>>(segment+3))&15);
        unsigned magnitude=((((u&15)*8+132)<<(u>>4))-132+64)>>7;
        s->pcm_value=linear<0?-(int)magnitude:(int)magnitude;
    }
    s->pcm_phase+=8000;
    return s->pcm_value;
}
/* Exact signed G.711 linear value, directly indexed by the wire byte. */
static const int16_t ulaw_linear[256] GBA_ROM_SYMBOLS={
    -32124,-31100,-30076,-29052,-28028,-27004,-25980,-24956,-23932,-22908,-21884,-20860,-19836,-18812,-17788,-16764,
    -15996,-15484,-14972,-14460,-13948,-13436,-12924,-12412,-11900,-11388,-10876,-10364,-9852,-9340,-8828,-8316,
    -7932,-7676,-7420,-7164,-6908,-6652,-6396,-6140,-5884,-5628,-5372,-5116,-4860,-4604,-4348,-4092,
    -3900,-3772,-3644,-3516,-3388,-3260,-3132,-3004,-2876,-2748,-2620,-2492,-2364,-2236,-2108,-1980,
    -1884,-1820,-1756,-1692,-1628,-1564,-1500,-1436,-1372,-1308,-1244,-1180,-1116,-1052,-988,-924,
    -876,-844,-812,-780,-748,-716,-684,-652,-620,-588,-556,-524,-492,-460,-428,-396,
    -372,-356,-340,-324,-308,-292,-276,-260,-244,-228,-212,-196,-180,-164,-148,-132,
    -120,-112,-104,-96,-88,-80,-72,-64,-56,-48,-40,-32,-24,-16,-8,0,
    32124,31100,30076,29052,28028,27004,25980,24956,23932,22908,21884,20860,19836,18812,17788,16764,
    15996,15484,14972,14460,13948,13436,12924,12412,11900,11388,10876,10364,9852,9340,8828,8316,
    7932,7676,7420,7164,6908,6652,6396,6140,5884,5628,5372,5116,4860,4604,4348,4092,
    3900,3772,3644,3516,3388,3260,3132,3004,2876,2748,2620,2492,2364,2236,2108,1980,
    1884,1820,1756,1692,1628,1564,1500,1436,1372,1308,1244,1180,1116,1052,988,924,
    876,844,812,780,748,716,684,652,620,588,556,524,492,460,428,396,
    372,356,340,324,308,292,276,260,244,228,212,196,180,164,148,132,
    120,112,104,96,88,80,72,64,56,48,40,32,24,16,8,0,
};
static int pcm_next(modem_tones_t *s)
{
    if(s->pcm_phase>=RATE){
        s->pcm_phase-=RATE;
        uint8_t code=digital_code(s);
        s->source_crc=(s->source_crc^code)*UINT32_C(16777619);s->source_symbols++;
        if(s->stage==DIL)s->dil_crc=(s->dil_crc^code)*UINT32_C(16777619);
        int linear=ulaw_linear[code];
        /* Conservative speaker-monitor smoothing (3-tap unity-gain FIR).
         * Keep the source DS0 stream untouched and preserve DIL's dynamic
         * range by allowing all 128 magnitudes before 8-bit quantisation. */
        int filtered=(linear+6*s->pcm_prev1+s->pcm_prev2)>>3;
#ifdef GBA_NEGOTIATE
        /* Model a separate full-resolution clean virtual line with a
         * deterministic short echo after B1 starts. Do not expose codewords
         * or transmitted bits to the receiving side. The audio monitor
         * keeps its original independent gain and smoothing. */
        if(s->stage==B1D||s->stage==DATA)
            s->line_value=linear+((s->stage==B1D&&s->pos==1)?0:(s->pcm_prev1>>3));
#endif
        s->pcm_prev2=s->pcm_prev1;s->pcm_prev1=linear;
        unsigned shift=s->stage==DIL?8:7;
        int absval=filtered<0?-filtered:filtered;
        int sample=(absval+(1<<(shift-1)))>>shift;
        s->pcm_value=filtered<0?-sample:sample;
    }
    s->pcm_phase+=8000;
    return s->pcm_value;
}
/* 600-baud INFO and the 3200-baud upstream primary channel use a live
 * fixed-point RRC interpolator, with 64 fractional phases. */
static unsigned gpa(modem_tones_t *s,unsigned bit)
{
    unsigned b=(bit^(s->up_scrambler>>22)^(s->up_scrambler>>4))&1;
    s->up_scrambler=((s->up_scrambler<<1)|b)&0x7fffff;
    return b;
}
static void info_symbol(modem_tones_t *s,int16_t *re,int16_t *im)
{
    const uint8_t *bits;unsigned len;
    switch(s->stage){
    case INFO_A0:bits=INFO0A;len=INFO0A_N;break;
    case INFO_D0:bits=INFO0D;len=INFO0D_N;break;
    case INFO_A1:
#ifdef GBA_NEGOTIATE
        bits=dil_profiles[dil_selection].info1a;
#else
        bits=INFO1A;
#endif
        len=INFO1A_N;break;
    default:bits=INFO1D;len=INFO1D_N;break;
    }
    *im=0;
    if(s->symbol_index>=len){*re=0;return;}
    if(bits[s->symbol_index])s->up_diff^=1;
    *re=s->up_diff?-16383:16383;
}
static void upstream_symbol(modem_tones_t *s,int16_t *re,int16_t *im)
{
    static const int16_t constellation[4][2]={{-11585,-11585},{-11585,11585},{11585,11585},{11585,-11585}};
    unsigned idx=0;
#ifdef GBA_DUPLEX
    if(s->stage==UP_DATA) {
        active_tx_symbol(UP_TX(s),s->symbol_index,re,im);
    } else
#endif
    if(s->stage==UP_B1) {
        *re=UP_B1_IQ[s->symbol_index][0];*im=UP_B1_IQ[s->symbol_index][1];
    } else if(s->stage==UP_PP) {
        *re=PP_IQ[s->msg_pos][0];*im=PP_IQ[s->msg_pos][1];
        if(++s->msg_pos==48)s->msg_pos=0;
    } else if(s->stage==UP_S||s->stage==UP_SBAR||s->stage==UP_S2||
              s->stage==UP_SBAR2||s->stage==UP_S3||s->stage==UP_SBAR3) {
        idx=(s->symbol_index&1)?3:0;
        if(s->stage==UP_SBAR||s->stage==UP_SBAR2||s->stage==UP_SBAR3)idx^=2;
        *re=constellation[idx][0];*im=constellation[idx][1];
    } else {
        const uint8_t *message=0; unsigned len=0;
        switch(s->stage){
        case UP_JA:
#ifdef GBA_NEGOTIATE
            if(dil_selection!=4){message=dil_profiles[dil_selection].ja;len=dil_profiles[dil_selection].ja_n;break;}
#endif
            message=JA_BITS;len=JA_BITS_N;break;
        case UP_CPT:message=CPT_BITS;len=CPT_BITS_N;break;
        case UP_CP:message=CP_BITS;len=CP_BITS_N;break;
        case UP_CPA:message=CPA_BITS;len=CPA_BITS_N;break;
        default:break;
        }
        for(unsigned i=0;i<2;i++) {
            unsigned bit=message?message[s->msg_pos]:1;
            if(message&&++s->msg_pos==len)s->msg_pos=0;
            idx|=gpa(s,bit)<<i;
        }
        if(s->stage!=UP_TRN)idx=(s->up_diff+idx)&3;
        s->up_diff=idx;*re=constellation[idx][0];*im=constellation[idx][1];
    }
    s->up_crc=(s->up_crc^(uint16_t)*re)*UINT32_C(16777619);
    s->up_crc=(s->up_crc^(uint16_t)*im)*UINT32_C(16777619);
    s->up_symbols++;
}
/* Three groups of seven actual symbol signs select exact partial
 * sums. No transmitter data or finished waveforms are precomputed. */
static inline int32_t qpsk_sum(const int32_t f[3][128],uint32_t bits)
{
    return f[0][bits&127]+f[1][(bits>>7)&127]+f[2][(bits>>14)&127];
}
/* Reconstruct the exact packed I/Q history only when leaving a
 * homogeneous QPSK span. The normal QPSK path carries sign masks. */
__attribute__((noinline)) static void qpsk_restore(modem_tones_t *s)
{
    uint32_t a=s->qpsk_i,b=s->qpsk_q;
    static const uint32_t iq[4]={0xd2bfd2bf,0xd2bf2d41,0x2d41d2bf,0x2d412d41};
    for(unsigned k=0;k<21;k++){
        s->hist.word[k]=iq[(a&1)|((b&1)<<1)];a>>=1;b>>=1;
    }
}
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
__attribute__((section(".romtext"),noinline)) unsigned tones_prep_up(modem_tones_t *s){
    if((s->stage>CJ&&s->stage!=CI&&s->stage!=UP_B1&&s->stage!=UP_DATA)||UP_TX(s)->prepared>=UP_DATA_N/8)return 0;
    return active_tx_tick(UP_TX(s),up_source,sizeof up_source);
}
__attribute__((section(".romtext"),noinline)) unsigned tones_up_prepared(void){return gba_up_tx.prepared;}
__attribute__((section(".romtext"),noinline)) unsigned tones_up_missed(void){return gba_up_tx.missed;}
#endif
static int shaped_next(modem_tones_t *s)
{
    unsigned info=is_info(s->stage),n=21;
    if(s->symbol_phase>=RATE) {
        s->symbol_phase-=RATE;
        int16_t re,im;
        if(info)info_symbol(s,&re,&im);else upstream_symbol(s,&re,&im);
        if(info){
            /* INFO is real-valued ±16383, with zeros after its frame.
             * The history resets on each new control-channel stage. */
            s->qpsk_i=(s->qpsk_i<<2)|(re>0?1:re<0?2:0);
        }else{
        unsigned qpsk=
#ifdef GBA_NEGOTIATE
            s->stage!=UP_DATA&&
#endif
            (re==11585||re==-11585)&&(im==11585||im==-11585);
        if(s->qpsk_run!=21||!qpsk){
            if(s->qpsk_run==21)qpsk_restore(s);
        /* Shift newest-first packed complex samples in groups of four.
         * The 21-word history has no remainder after five four-word shifts. */
#if defined(__arm__) && !defined(__APPLE__)
#ifdef GBA_NEGOTIATE
        uint32_t *from=s->hist.word+n-1,*to=from+1;
        __asm__ volatile(
            ".rept 5\n"
            "ldmdb %[src]!, {r4-r7}\n"
            "stmdb %[dst]!, {r4-r7}\n"
            ".endr"
            : [src] "+&r"(from),[dst] "+&r"(to)
            : : "r4","r5","r6","r7","cc","memory");
#else
        uint32_t *from=s->hist.word+n-1,*to=from+1;
        unsigned groups=(n-1)>>2;
        __asm__ volatile(
            "1: ldmdb %[src]!, {r4-r7}\n"
            "stmdb %[dst]!, {r4-r7}\n"
            "subs %[groups], %[groups], #1\n"
            "bne 1b"
            : [src] "+&r"(from),[dst] "+&r"(to),[groups] "+&r"(groups)
            : : "r4","r5","r6","r7","cc","memory");
#endif
#else
        for(unsigned j=n-1;j>0;--j)s->hist.word[j]=s->hist.word[j-1];
#endif
        s->hist.iq[0][0]=re;s->hist.iq[0][1]=im;
        }
        if(qpsk){
            s->qpsk_i=(s->qpsk_i<<1)|(re>0);
            s->qpsk_q=(s->qpsk_q<<1)|(im>0);
            if(s->qpsk_run<21)s->qpsk_run++;
        }else s->qpsk_run=0;
        }
        s->symbol_index++;
    }
    unsigned phase=s->symbol_phase>>7;
    const int16_t *coeff=active_rrc[phase];
    int32_t re=0,im=0;
    if(info){
        const int32_t (*f)[64]=info_fir[phase];
        uint32_t a=s->qpsk_i;
        re=f[0][a&63]+f[1][(a>>6)&63]+f[2][(a>>12)&63];
    }else if(s->qpsk_run==21){
        const int32_t (*f)[128]=qpsk_fir[phase];
        re=qpsk_sum(f,s->qpsk_i);im=qpsk_sum(f,s->qpsk_q);
    }else{
#if defined(__arm__) && !defined(__APPLE__)
    /* Post-index both input streams and unroll three taps;
     * put the coefficient in Rs for ARM7 early multiplier termination. */
#ifdef GBA_NEGOTIATE
    const uint32_t *iq=s->hist.word;
    unsigned groups=7;
    int k,x;
    /* Packed history is aligned, so one burst fetches three I/Q pairs.
     * Unpack with shifts instead of two independent signed halfword loads. */
    __asm__ volatile(
        "1:\n"
        "ldmia %[iq]!, {r4-r6}\n"
        ".irp pair,r4,r5,r6\n"
        "ldrsh %[k], [%[coeff]], #2\n"
#if defined(__ARM_FEATURE_DSP) && !defined(BAUD_ARM9_BASELINE)
        /* ARMv5TE and later: select the signed I/Q halfwords directly.
         * The ARM7TDMI cartridge retains the original sequence below. */
        "smlabb %[re], \\pair, %[k], %[re]\n"
        "smlatb %[im], \\pair, %[k], %[im]\n"
#else
        "mov %[x], \\pair, lsl #16\n"
        "mov %[x], %[x], asr #16\n"
        "mla %[re], %[x], %[k], %[re]\n"
        "mov %[x], \\pair, asr #16\n"
        "mla %[im], %[x], %[k], %[im]\n"
#endif
        ".endr\n"
        "subs %[groups], %[groups], #1\n"
        "bne 1b"
        : [coeff] "+&r"(coeff), [iq] "+&r"(iq), [groups] "+&r"(groups),
          [re] "+&r"(re), [im] "+&r"(im), [k] "=&r"(k), [x] "=&r"(x)
        : : "r4","r5","r6","cc","memory");
#else
    const int16_t *iq=&s->hist.iq[0][0];
    unsigned groups=7;
    int k,x;
    __asm__ volatile(
        "1:\n"
        ".rept 3\n"
        "ldrsh %[k], [%[coeff]], #2\n"
        "ldrsh %[x], [%[iq]], #2\n"
        "mla %[re], %[x], %[k], %[re]\n"
        "ldrsh %[x], [%[iq]], #2\n"
        "mla %[im], %[x], %[k], %[im]\n"
        ".endr\n"
        "subs %[groups], %[groups], #1\n"
        "bne 1b"
        : [coeff] "+&r"(coeff), [iq] "+&r"(iq), [groups] "+&r"(groups),
          [re] "+&r"(re), [im] "+&r"(im), [k] "=&r"(k), [x] "=&r"(x)
        : : "cc","memory");
#endif
#else
    for(unsigned j=0;j<n;j+=3){
        int k=coeff[j],k1=coeff[j+1],k2=coeff[j+2];
        re+=s->hist.iq[j][0]*k;im+=s->hist.iq[j][1]*k;
        re+=s->hist.iq[j+1][0]*k1;im+=s->hist.iq[j+1][1]*k1;
        re+=s->hist.iq[j+2][0]*k2;im+=s->hist.iq[j+2][1]*k2;
    }
#endif
    }
    s->symbol_phase+=info?600:3200;
    uint32_t p=s->phase;
    uint32_t step=info?STEP(s->stage==INFO_A0||s->stage==INFO_A1?2400:1200)
                      :UINT32_C(958698057); /* round(1828.571428 * 2^32/8192) */
    s->phase+=step;
    /* I*cos - Q*sin at the carrier. Reduce first to avoid overflow. */
    int32_t y=Q14(Q14(re)*sine256[(p+UINT32_C(0x40000000))>>24]
                 -Q14(im)*sine256[p>>24]);
#ifdef GBA_NEGOTIATE
    /* Separate higher-resolution virtual line. Speaker quantisation
     * and monitor gain do not enter a data-mode receiver. */
    if(s->stage==UP_B1||s->stage==UP_DATA)s->line_value=y>>2;
#endif
    int out=Q14(y*(info?56:46));
    if(info&&(s->stage==INFO_A0||s->stage==INFO_A1))out+=Q14(28*wave(&s->phase2,STEP(1800)));
    return out;
}
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
/* The stable DATA lane has no training-stage dispatch or DIL gain branch.
 * Retain the full resolution, independent simulated line sample. */
__attribute__((noinline)) int8_t tones_data_render(modem_tones_t *s)
{
    s->pos++;
    if(s->pcm_phase>=RATE){
        s->pcm_phase-=RATE;
        unsigned code=live_data_code(s);
        s->source_crc=(s->source_crc^code)*UINT32_C(16777619);s->source_symbols++;
        int linear=ulaw_linear[code],prev=s->pcm_prev1;
        int filtered=(linear+6*prev+s->pcm_prev2)>>3;
        s->line_value=linear+(prev>>3);
        s->pcm_prev2=prev;s->pcm_prev1=linear;
        int mag=filtered<0?-filtered:filtered;
        int sample=(mag+64)>>7;
        s->pcm_value=filtered<0?-sample:sample;
    }
    s->pcm_phase+=8000;
    int v=s->pcm_value;
    if(v>127)v=127;
    if(v< -128)v= -128;
    return (int8_t)v;
}
#endif
int8_t tones_render(modem_tones_t *s)
{
    if(s->stage==DONE)return 0;
#if defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
    if(s->stage==DATA)return tones_data_render(s);
#endif
    uint32_t p=s->pos++;
    int v=0;
#if defined(GBA_DUPLEX) && defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
    if(s->stage==UP_DATA)goto primary_data;
#endif
    switch(s->stage) {
    case DIAL:
        /* NZ-style 400 Hz dial tone; locally generated, no line. */
        v=Q14(wave(&s->phase,STEP(400))*50);
        break;
    case DIGITS: {
        /* 80 ms dual tone then 80 ms silence per digit. */
        unsigned d=0, t=p;
        while(t>=MS(160) && d<3) { t-=MS(160); d++; }
        if(t<MS(80))
            v=Q14(38*wave(&s->phase,STEP(dial_low[d]))+
                  38*wave(&s->phase2,STEP(dial_high[d])));
        break;
    }
    #ifndef GBA_NEGOTIATE
    case BIS_MRE:
        /* V.8bis Table 1/2, initiating MRe at -13.5 dB relative level. */
        if(p<MS(400))v=Q14(10*wave(&s->phase,STEP(1375))+10*wave(&s->phase2,STEP(2002)));
        else v=Q14(14*wave(&s->phase,STEP(650)));
        break;
    case BIS_ESR:
        /* ESr segment 1, segment 2 is the V.21(H) mark in BIS_MS. */
        v=Q14(46*wave(&s->phase,STEP(1529))+46*wave(&s->phase2,STEP(2225)));
        break;
    case BIS_MS_FSK:case BIS_ACK_FSK: {
        unsigned high=s->stage==BIS_MS_FSK;
        const uint8_t *bits=high?BIS_MS:BIS_ACK;
        unsigned n=high?BIS_MS_N:BIS_ACK_N;
        unsigned b=s->bit<n?bits[s->bit]:1;
        v=Q14(65*wave(&s->phase,STEP(high?(b?1650u:1850u):(b?980u:1180u))));
        s->bit_clock+=300;
        if(s->bit_clock>=RATE){s->bit_clock-=RATE;s->bit++;}
        break;
    }
    #endif
    case ANSAM:
        /* V.8 ANSam/: 2100 Hz, 15 Hz AM at 20%, reversals every 450 ms. */
        if(p==s->hop) { s->phase+=HALF; s->hop+=MS(450); }
        v=Q14(wave(&s->phase,STEP(2100))*(65+Q14(13*wave(&s->am,STEP(15)))));
        break;
    case CI: case CM: case JM: case CJ: {
        unsigned b=fsk_bit(s->bit,s->stage==CI?ci:s->stage==CM?cm:s->stage==JM?jm:0);
        uint32_t freq=s->stage==JM?(b?1650u:1850u):(b?980u:1180u);
        v=Q14(65*wave(&s->phase,STEP(freq)));
#ifndef GBA_DUPLEX
        if(s->stage==CM && p<MS(300)) {
            /* Monitor both ends during the initial CM. Fade answerer out
             * over 20ms rather than add a hard audible cut. */
            int level=24;
            if(p>=MS(280))level=(int)((MS(300)-p)*24u>>7);
            v+=Q14(wave(&s->phase2,STEP(2100))*(level+Q14((level>>2)*wave(&s->am,STEP(15)))));
        }
        #endif
        s->bit_clock+=300;
        if(s->bit_clock>=RATE) {
            s->bit_clock-=RATE;
            if(++s->bit==(s->stage==CI?30:90) && s->stage!=CJ) s->bit=0;
        }
        break;
    }
    case TONE_A: case TONE_B:
        if(p==MS(120)) s->phase+=HALF;
        if(s->stage==TONE_A)
            v=Q14(40*wave(&s->phase,STEP(2400))+45*wave(&s->phase2,STEP(1800)));
        else v=Q14(65*wave(&s->phase,STEP(1200)));
        break;
    case L1: case L2: {
        int sum=analog_probe_sum[s->probe_count++&4095];
        /* L1 is 6 dB above L2; preserve the phase across the transition. */
        v=Q14(sum*(s->stage==L1?8:4));
        break;
    }
    case PCM_L1:case PCM_L2:v=pcm_probe(s);break;
    case SD:case SD_BAR:case TRN1D:case JD:case JD_PRIME:case DIL:
    case RI:case RI_BAR:case TRN2D:case MP:case MPA:case ED:case B1D:
#if !defined(GBA_NEGOTIATE) || !defined(__arm__) || defined(__APPLE__)
    case DATA:
#endif
        v=pcm_next(s);break;
    case UP_B1:case UP_DATA:
#ifdef GBA_DUPLEX
        /* Prepare the next eight-symbol frame only in non-symbol
         * samples (12–13 opportunities per mapping frame). */
        #if !defined(GBA_NEGOTIATE) || !defined(__arm__) || defined(__APPLE__)
        if(s->symbol_phase<RATE&&UP_TX(s)->prepared<UP_DATA_N/8&&
           UP_TX(s)->prepared<UP_TX(s)->consumed+UP_TX_RING)
            active_tx_tick(UP_TX(s),up_source,sizeof up_source);
#endif
#endif
        /* fall through */
    case INFO_A0:case INFO_D0:case INFO_A1:case INFO_D1:
    case UP_S:case UP_SBAR:case UP_PP:case UP_TRN:case UP_JA:case UP_S2:
    case UP_SBAR2:case UP_S3:case UP_SBAR3:case UP_CPT:case UP_CP:case UP_CPA:case UP_E:
#if defined(GBA_DUPLEX) && defined(GBA_NEGOTIATE) && defined(__arm__) && !defined(__APPLE__)
        primary_data:
#endif
        v=shaped_next(s);
        /* Ri continues from the digital side while the analogue side
         * transmits CPt. End on a six-symbol frame boundary. */
#ifndef GBA_DUPLEX
        if(s->stage==UP_CPT)v+=pcm_next(s)/2;
#endif
        break;
    default: break;
    }
    if(v>127) v=127;
    if(v< -128) v= -128;
    return (int8_t)v;
}

int8_t tones_next(modem_tones_t *s) {
    if(s->stage==DONE)return 0;
    if(s->pos>=stage_samples[s->stage])
        tones_enter(s,s->stage==CONNECTED||s->stage==BIS_END?DONE:s->stage+1);
    return tones_render(s);
}
