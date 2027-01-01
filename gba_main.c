#include <stdint.h>
#include "demo.h"
#ifdef GBA_DUPLEX
#include "v21_rx.h"
#endif
#ifdef GBA_NEGOTIATE
#define FONT_STORAGE __attribute__((section(".romsymbols")))
#endif
#include "font5x7.h"
#include "protocol_fixture.h"
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG32(a) (*(volatile uint32_t *)(a))
#define DISPCNT REG16(0x04000000)
#define SOUND_H REG16(0x04000082)
#define SOUND_X REG16(0x04000084)
#define SOUND_BIAS REG16(0x04000088)
#define FIFO_A REG32(0x040000a0)
#define FIFO_B REG32(0x040000a4)
#define TM0D REG16(0x04000100)
#define TM0C REG16(0x04000102)
#define TM1D REG16(0x04000104)
#define TM1C REG16(0x04000106)
#define TM2D REG16(0x04000108)
#define TM2C REG16(0x0400010a)
#define KEYINPUT REG16(0x04000130)
#define IF REG16(0x04000202)
#define IME REG16(0x04000208)
#define TIMER1_BIT 0x10
#define PAL ((volatile uint16_t *)0x05000000)
#define VRAM ((volatile uint16_t *)0x06000000)
#define RGB(r,g,b) ((uint16_t)((r)|((g)<<5)|((b)<<10)))
#define MUTED RGB(9,13,15)
#define ACTIVE RGB(6,31,22)
#define FINISHED RGB(12,23,18)
typedef struct {
    uint32_t magic, produced, crc, stage, deadline_misses, repeats, peak;
    uint32_t source_symbols, source_crc, up_symbols, up_crc, dil_crc, overlap;
    uint32_t cycles_total, blocks, cycles_max, ui_updates, left_level, right_level, cpu_percent;
    uint32_t rx_low_bits,rx_low_crc,rx_high_bits,rx_high_crc,rx_low_bytes,rx_low_byte_crc,rx_high_bytes,rx_high_byte_crc;
    uint32_t rx_ci,rx_cm,rx_jm,rx_cj,v8_result,tx_left_stage,tx_right_stage;
    uint32_t info_mask,info_failed;
    uint32_t probe_mask,probe_failed,probe_energy[4],probe_notches[4];
    uint32_t sync_mask,sync_failed;
    uint32_t primary_mask,primary_failed,pp_good,pp_bad,trn_good,trn_bad,pp_crc,trn_crc;
    uint32_t down_mask,down_failed,trnd_good,trnd_bad,jd_frames,jd_bad,jdp_good,jdp_bad,jd_mask,jd_params,trnd_crc,jd_crc;
    uint32_t dil_good,dil_bad,dil_exact,dil_ambiguous,dil_range_crc,dil_received;
    uint32_t p4_mask,p4_failed,ri_good,bar_good,trn2_good,trn2_bad,mp_frames,mpa_frames,drn,rate_mask,trn2_crc,mp_crc,mpa_crc;
    uint32_t ed_good,ed_bad,data_mask,data_failed,b1_good,b1_bad,data_symbols,data_bits,data_frames,data_bytes,data_bad,data_hash,data_stuffed,data_bit_hash;
    uint32_t ja_frames,ja_bad,ja_hash;
} debug_t;
#define DEBUG (*(volatile debug_t *)0x02000000)
static demo_t tones;
#ifdef GBA_DUPLEX
static unsigned meter_left,meter_right,meter_blocks,meter_cycles;
static unsigned shown_left,shown_right,shown_cpu,shown_pct;
static unsigned panel_pending,receiver_pending;
static unsigned name_stage[2],name_pos[2],name_row[2];

#endif
__attribute__((section(".romtext"),noinline)) static void pixel(int x,int y,unsigned c)
{
    if((unsigned)x>=240 || (unsigned)y>=160) return;
    volatile uint16_t *p=VRAM+y*120+x/2;
    uint16_t old=*p;
    *p=(uint16_t)((x&1)?((old&255)|(c<<8)):((old&0xff00)|c));
}
__attribute__((section(".romtext"),noinline)) static void text(int x,int y,const char *s,unsigned c,int scale)
{
    for(;*s;s++,x+=6*scale) {
        unsigned i=(unsigned char)*s;
        if(i<32 || i>90) continue;
        for(int col=0;col<5;col++)
            for(int row=0;row<7;row++)
                if(font5x7[i-32][col]&(1u<<row))
                    for(int dy=0;dy<scale;dy++)
                        for(int dx=0;dx<scale;dx++)
                            pixel(x+col*scale+dx,y+row*scale+dy,c);
    }
}
#ifdef GBA_DUPLEX
/* All moving parts use palette entries: the expensive bitmap drawing happens
 * once at boot, so UI refresh never needs to blit during an audio deadline. */
#define LPHASE 16
#define RPHASE 24
#define LMETER 40
#define RMETER 56
#define CMETER 72
#define CDIGITS 96
#define LIT_L RGB(6,31,22)
#define LIT_R RGB(31,23,8)
#define DIM RGB(9,14,16)
__attribute__((section(".romtext"),noinline)) static void rect(int x,int y,int w,int h,unsigned color)
{
    for(int j=0;j<h;j++)for(int i=0;i<w;i++)pixel(x+i,y+j,color);
}
__attribute__((section(".romtext"),noinline)) static void bar(int x,int y,int count,int step,int w,unsigned base)
{
    for(int i=0;i<count;i++){PAL[base+i]=DIM;rect(x+i*step,y,w,6,base+i);}
}
/* Seven-segment CPU percentage, also implemented entirely in the palette. */
__attribute__((section(".romtext"),noinline)) static void digit_draw(int x,int y,unsigned base)
{
    rect(x+1,y,5,1,base+0);rect(x+6,y+1,1,3,base+1);
    rect(x+6,y+5,1,3,base+2);rect(x+1,y+8,5,1,base+3);
    rect(x,y+5,1,3,base+4);rect(x,y+1,1,3,base+5);
    rect(x+1,y+4,5,1,base+6);
}
static void digit_set(unsigned base,unsigned digit,uint16_t lit)
{
    static const uint8_t segments[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f,0};
    unsigned seg=segments[digit];
    for(unsigned i=0;i<7;i++)PAL[base+i]=(seg&(1u<<i))?lit:PAL[0];
}
/* Chunk each exact signal label into individual characters. Only one
 * seven-row glyph per audio block, with its own cycle-budget check. */
__attribute__((section(".romtext"),noinline)) static void signal_row(unsigned lane,unsigned pos,char ch,unsigned row)
{
    unsigned x=8+lane*120+pos*6,y=103;
    unsigned idx=(unsigned char)ch;
    if(idx<32||idx>90)idx=32;
    unsigned ink=lane?5:1;
    volatile uint16_t *v=VRAM+(y+row)*120+x/2;
    for(unsigned pair=0;pair<3;pair++){
        unsigned a=2*pair,b=a+1;
        unsigned ca=(font5x7[idx-32][a]&(1u<<row))?ink:0;
        unsigned cb=b<5&&(font5x7[idx-32][b]&(1u<<row))?ink:0;
        v[pair]=ca|(cb<<8);
    }
}
static unsigned lane_stage(const call_lane_t *lane){
    return tones.stage==DONE||lane->index>=lane->count?DONE:lane->m.stage;
}
static void signal_update(void)
{
    unsigned now[2]={lane_stage(&tones.caller),lane_stage(&tones.answer)};
    if(tones.stage==DONE)now[0]=now[1]=STAGES;
    for(unsigned lane=0;lane<2;lane++){
        if(now[lane]!=name_stage[lane]){
            name_stage[lane]=now[lane];name_pos[lane]=name_row[lane]=0;
            if(lane)DEBUG.tx_right_stage=now[lane]==STAGES?DONE:now[lane];
            else DEBUG.tx_left_stage=now[lane]==STAGES?DONE:now[lane];
        }
        if(name_pos[lane]<18){
            const char *name=now[lane]==STAGES?"ON HOOK":now[lane]==DONE?"SILENCE":
                now[lane]==UP_DATA?"31K TX FIXTURE":stage_name[now[lane]];
            unsigned p=name_pos[lane];
            char ch=' ';
            for(unsigned i=0;i<=p&&name[i];i++)if(i==p)ch=name[i];
            signal_row(lane,p,ch,name_row[lane]);
            if(++name_row[lane]==7){name_row[lane]=0;name_pos[lane]++;}
            return;
        }
    }
}
#ifdef GBA_NEGOTIATE
__attribute__((section(".romtext"),noinline))
#endif
static unsigned lane_group(const call_lane_t *lane)
{
    if(tones.stage==DONE||lane->index>=lane->count)return 6;
    unsigned q=lane->m.stage;
    if(q==DONE)return 6;
    if(q<=CJ||q==CI)return 0;
    if(q<=INFO_A1)return 1;
    if(q==DIL)return 3;
    if(q<=UP_SBAR3)return 2;
    if(q==DATA||q==UP_DATA)return 5;
    return 4;
}
#ifdef GBA_NEGOTIATE
__attribute__((section(".romtext"),noinline))
static void phase4_panel(void)
{
    if(tones.p4_active){
        DEBUG.p4_mask=tones.p4.mask;DEBUG.p4_failed=tones.p4.failed;
        DEBUG.ri_good=tones.p4.ri_good;DEBUG.bar_good=tones.p4.bar_good;
        DEBUG.trn2_good=tones.p4.trn_good;DEBUG.trn2_bad=tones.p4.trn_bad;
        DEBUG.mp_frames=tones.p4.mp_frames;DEBUG.mpa_frames=tones.p4.mpa_frames;
        DEBUG.drn=tones.p4.drn;DEBUG.rate_mask=tones.p4.rate_mask;
        DEBUG.trn2_crc=tones.p4.trn_crc;DEBUG.mp_crc=tones.p4.mp_crc;DEBUG.mpa_crc=tones.p4.mpa_crc;
        DEBUG.ed_good=tones.p4.ed_good;DEBUG.ed_bad=tones.p4.ed_bad;
    }else{
        DEBUG.p4_mask=DEBUG.p4_failed=0;
        DEBUG.ri_good=DEBUG.bar_good=DEBUG.trn2_good=DEBUG.trn2_bad=0;
        DEBUG.mp_frames=DEBUG.mpa_frames=DEBUG.drn=DEBUG.rate_mask=0;
        DEBUG.trn2_crc=DEBUG.mp_crc=DEBUG.mpa_crc=0;
        DEBUG.ed_good=DEBUG.ed_bad=0;
    }
    for(unsigned n=0;n<6;n++)PAL[143+n]=(DEBUG.p4_mask&(1u<<n))?LIT_R:DIM;
 }
__attribute__((section(".romtext"),noinline))
static void data_panel(void)
{
    if(tones.data_active){
        DEBUG.data_mask=tones.data_mask;DEBUG.data_failed=tones.data_failed;
        DEBUG.b1_good=tones.data.b1_good;DEBUG.b1_bad=tones.data.b1_bad;
        DEBUG.data_symbols=tones.data.data_symbols;DEBUG.data_bits=tones.data.decoded_bits;
        DEBUG.data_frames=tones.data.frames;DEBUG.data_bytes=tones.data.bytes;
        DEBUG.data_bad=tones.data.bad_frames;DEBUG.data_hash=tones.data.byte_hash;
        DEBUG.data_stuffed=tones.data.stuffed;DEBUG.data_bit_hash=tones.data.bit_hash;
    }else{
        DEBUG.data_mask=DEBUG.data_failed=DEBUG.b1_good=DEBUG.b1_bad=0;
        DEBUG.data_symbols=DEBUG.data_bits=DEBUG.data_frames=DEBUG.data_bytes=0;
        DEBUG.data_bad=DEBUG.data_hash=DEBUG.data_stuffed=DEBUG.data_bit_hash=0;
    }
    PAL[149]=(DEBUG.data_mask&1)?LIT_R:DIM;PAL[150]=(DEBUG.data_mask&2)?LIT_R:DIM;
}

#endif
/* Keep receive telemetry and the level/CPU meters on separate audio
 * blocks. This preserves the 32 Hz refresh without stacking their
 * worst-case costs in the same 8192-cycle deadline. */
__attribute__((noinline))
static void receiver_panel_update(void)
{
    /* These indicators are driven solely by received FSK payload, not the script. */
    PAL[120]=tones.rx_low.ci?LIT_L:DIM; PAL[121]=tones.rx_low.cm?LIT_L:DIM;
    PAL[122]=tones.rx_high.jm?LIT_R:DIM; PAL[123]=tones.rx_low.cj?LIT_L:DIM;
    DEBUG.rx_low_bits=tones.rx_low.bit_count; DEBUG.rx_low_crc=tones.rx_low.bit_crc;
    DEBUG.rx_high_bits=tones.rx_high.bit_count; DEBUG.rx_high_crc=tones.rx_high.bit_crc;
    DEBUG.rx_low_bytes=tones.rx_low.byte_count; DEBUG.rx_low_byte_crc=tones.rx_low.byte_crc;
    DEBUG.rx_high_bytes=tones.rx_high.byte_count; DEBUG.rx_high_byte_crc=tones.rx_high.byte_crc;
    DEBUG.rx_ci=tones.rx_low.ci; DEBUG.rx_cm=tones.rx_low.cm;
    DEBUG.rx_jm=tones.rx_high.jm; DEBUG.rx_cj=tones.rx_low.cj;
#ifdef GBA_NEGOTIATE
    DEBUG.v8_result=tones.v8_result;
    DEBUG.info_mask=tones.info_mask; DEBUG.info_failed=tones.info_failed;
    DEBUG.probe_mask=tones.probe_mask; DEBUG.probe_failed=tones.probe_failed;
    DEBUG.sync_mask=tones.sync_mask; DEBUG.sync_failed=tones.sync_failed;
    DEBUG.primary_mask=tones.primary_mask; DEBUG.primary_failed=tones.primary_failed;
    DEBUG.pp_good=tones.pp_good; DEBUG.pp_bad=tones.pp_bad; DEBUG.trn_good=tones.trn_good; DEBUG.trn_bad=tones.trn_bad;
    DEBUG.pp_crc=tones.pp_crc;DEBUG.trn_crc=tones.trn_crc;
    DEBUG.ja_frames=tones.ja_frames;DEBUG.ja_bad=tones.ja_bad;DEBUG.ja_hash=tones.ja_hash;PAL[151]=tones.ja_frames==3?LIT_L:DIM;
    PAL[137]=(tones.primary_mask&1)?LIT_L:DIM;PAL[138]=(tones.primary_mask&2)?LIT_L:DIM;
    DEBUG.down_mask=tones.down_mask;DEBUG.down_failed=tones.down_failed;
    if(tones.down_mask||tones.down_failed){
        DEBUG.trnd_good=tones.down.trn_good;DEBUG.trnd_bad=tones.down.trn_bad;
        DEBUG.jd_frames=tones.down.frames;DEBUG.jd_bad=tones.down.frame_bad;
        DEBUG.jdp_good=tones.down.prime_good;DEBUG.jdp_bad=tones.down.prime_bad;
        DEBUG.jd_mask=tones.down.rate_mask;DEBUG.jd_params=tones.down.params;
        DEBUG.trnd_crc=tones.down.trn_crc;DEBUG.jd_crc=tones.down.jd_crc;
    }else{
        DEBUG.trnd_good=DEBUG.trnd_bad=DEBUG.jd_frames=DEBUG.jd_bad=0;
        DEBUG.jdp_good=DEBUG.jdp_bad=DEBUG.jd_mask=DEBUG.jd_params=0;
        DEBUG.trnd_crc=DEBUG.jd_crc=0;
    }
    for(unsigned n=0;n<4;n++)PAL[139+n]=(tones.down_mask&(1u<<n))?LIT_R:DIM;
    DEBUG.dil_good=tones.dil.good;DEBUG.dil_bad=tones.dil.bad;
    DEBUG.dil_exact=tones.dil.exact;DEBUG.dil_ambiguous=tones.dil.ambiguous;
    DEBUG.dil_range_crc=tones.dil.range_crc;DEBUG.dil_received=tones.dil.symbols;
    if((tones.p4_active&&(tones.p4.mask!=63||DEBUG.p4_mask!=63))||
       (!tones.p4_active&&(DEBUG.p4_mask||DEBUG.p4_failed||DEBUG.ri_good)))phase4_panel();
    if((tones.data_active&&(tones.data_mask!=3||DEBUG.data_mask!=3))||(!tones.data_active&&(DEBUG.data_mask||DEBUG.data_failed||DEBUG.b1_good)))data_panel();
    for(unsigned n=0;n<4;n++)PAL[133+n]=(tones.sync_mask&(1u<<n))?(n<2?LIT_L:LIT_R):DIM;
    for(unsigned n=0;n<4;n++){
        if(tones.probe_mask&(1u<<n)){DEBUG.probe_energy[n]=tones.probes[n].signal;DEBUG.probe_notches[n]=tones.probes[n].notches;}
        else DEBUG.probe_energy[n]=DEBUG.probe_notches[n]=0;
        PAL[129+n]=(tones.probe_mask&(1u<<n))?(n<2?LIT_L:LIT_R):DIM;
    }
    for(unsigned n=0;n<4;n++)PAL[125+n]=(tones.info_mask&(1u<<n))?(n&1?LIT_R:LIT_L):DIM;
    PAL[3]=(tones.v8_result==2||tones.info_failed||tones.probe_failed||tones.sync_failed||tones.primary_failed||tones.down_failed||DEBUG.p4_failed||DEBUG.data_failed)?RGB(31,3,3):RGB(31,23,8);
    PAL[124]=(tones.v8_result==2||tones.info_failed||tones.probe_failed||tones.sync_failed||tones.primary_failed||tones.down_failed||DEBUG.p4_failed||DEBUG.data_failed)?RGB(31,3,3):PAL[0];
#endif
}
static void panel_levels(void)
{
    unsigned l=lane_group(&tones.caller),r=lane_group(&tones.answer);
    for(unsigned i=0;i<7;i++){
        PAL[LPHASE+i]=i==l?LIT_L:DIM;
        PAL[RPHASE+i]=i==r?LIT_R:DIM;
    }
    for(unsigned i=0;i<12;i++){
        PAL[LMETER+i]=i<shown_left?LIT_L:DIM;
        PAL[RMETER+i]=i<shown_right?LIT_R:DIM;
    }
    DEBUG.tx_left_stage=lane_stage(&tones.caller);DEBUG.tx_right_stage=lane_stage(&tones.answer);
    DEBUG.left_level=shown_left;DEBUG.right_level=shown_right;
}
static void panel_cpu(void)
{
    for(unsigned i=0;i<20;i++)
        PAL[CMETER+i]=i<shown_cpu?(i<15?LIT_L:LIT_R):DIM;
    unsigned val=shown_pct,tens=0,hundreds=10;
    if(val>=100){hundreds=1;val-=100;}
    while(val>=10){tens++;val-=10;}
    uint16_t lit=shown_pct>=75?LIT_R:LIT_L;
    digit_set(CDIGITS,hundreds,lit);
    digit_set(CDIGITS+7,tens||hundreds==1?tens:10,lit);
    digit_set(CDIGITS+14,val,lit);
    /* Red deadline indicator is separate from the load meter. */
    unsigned miss=DEBUG.deadline_misses;
    PAL[4]=miss?PAL[0]:LIT_L;
    PAL[6]=miss?RGB(31,4,4):PAL[0];
    DEBUG.ui_updates++;DEBUG.cpu_percent=shown_pct;
}
__attribute__((section(".romtext"),noinline)) static void draw_duplex(void)
{
    text(149,22,"RX:",2,1);
    text(171,22,"CI",120,1);text(186,22,"CM",121,1);
    text(201,22,"JM",122,1);text(216,22,"CJ",123,1);
    rect(8,31,224,1,2);
    text(8,36,"CALLER L / TX",1,1); PAL[5]=LIT_R;
    text(128,36,"ANSWER R / TX",5,1);
    static const char *const label[]={"DIAL / V.8","INFO / PROBE","TRAINING","DIL","PHASE 4","DATA","IDLE / END"};
    for(unsigned i=0;i<7;i++){
        int y=45+8*i;
        PAL[LPHASE+i]=DIM; PAL[RPHASE+i]=DIM;
        rect(8,y,4,6,LPHASE+i); text(15,y,label[i],LPHASE+i,1);
        rect(128,y,4,6,RPHASE+i); text(135,y,label[i],RPHASE+i,1);
    }
    bar(8,113,12,8,6,LMETER);bar(128,113,12,8,6,RMETER);
    text(8,122,"CPU",2,1);bar(32,122,20,7,5,CMETER);
    digit_draw(177,121,CDIGITS);digit_draw(186,121,CDIGITS+7);digit_draw(195,121,CDIGITS+14);
    /* Percent glyph, since the tiny font omits punctuation. */
    rect(206,122,2,2,2);rect(210,127,2,2,2);
    pixel(211,122,2);pixel(210,123,2);pixel(209,124,2);pixel(208,125,2);pixel(207,126,2);pixel(206,127,2);
    text(8,132,"AUDIO DEADLINES",2,1);text(110,132,"OK",4,1);text(134,132,"MISS",6,1);
    rect(199,132,7,7,4);
    #ifdef GBA_NEGOTIATE
    rect(90,53,4,6,125);rect(98,53,4,6,127);
    rect(210,53,4,6,126);rect(218,53,4,6,128);
    rect(106,53,4,6,129);rect(114,53,4,6,130);
    rect(226,53,4,6,131);rect(234,53,4,6,132);
    rect(90,61,4,6,133);rect(98,61,4,6,134);
    rect(106,61,4,6,137);rect(114,61,4,6,138);
    rect(210,61,4,6,135);rect(218,61,4,6,136);
    rect(226,61,4,6,139);rect(234,61,4,6,140);
    rect(226,69,4,6,141);rect(234,69,4,6,142);
    for(unsigned n=0;n<6;n++)rect(194+8*n,77,4,6,143+n);
    rect(226,85,4,6,149);rect(234,85,4,6,150);rect(114,69,4,6,151);
    text(8,145,"A RESTART B STOP L/R MUTE",2,1);
    text(184,145,"TIMEOUT",124,1);
#else
    text(8,145,"A RESTART    B STOP",2,1);
#endif
}
#endif
__attribute__((section(".romtext"),noinline)) static void draw(void)
{
    DISPCNT=0x0404; REG16(0x04000020)=0x100; REG16(0x04000026)=0x100;
    for(unsigned i=0;i<240*160/2;i++) VRAM[i]=0;
    PAL[0]=RGB(1,3,5); PAL[1]=RGB(18,31,25); PAL[2]=RGB(13,20,23);
    PAL[3]=RGB(31,23,8);
#ifdef GBA_DUPLEX
    text(8,4,"BAUD MODEM",1,2);
    #ifdef GBA_NEGOTIATE
    text(8,22,"V.8 INFO PROBE LIVE",3,1);
#else
    text(8,22,"V.90 STEREO / SCRIPTED",3,1);
#endif
    draw_duplex();
#else
    text(12,8,"BAUD MODEM",1,2);
#ifdef GBA_BIS_ONLY
    text(12,28,"V.8BIS / MRE ESR MS ACK1",2,1);
#else
    text(12,28,DIL_NAME,2,1);
#endif
    text(12,40,"SCRIPTED LINE - NO REAL CONNECTION",3,1);
    static const char *const groups[]={
#ifdef GBA_BIS_ONLY
        "WAIT","MRE","GAP","ESR","MS V.21H","GAP","ACK V.21L","COMPLETE"
#else
        "DIAL / V.8","INFO / PROBE","UPSTREAM PH3","DOWNSTREAM PH3",
        "DIL","PHASE 4","DATA","COMPLETE"
#endif
    };
    for(unsigned i=0;i<8;i++) {
        int x=i<4?12:128;
        int y=53+14*(int)(i<4?i:i-4);
        PAL[10+i]=MUTED;text(x,y,groups[i],10+i,1);
    }
    text(12,116,"SIGNAL PROGRESS",2,1);
    for(unsigned i=0;i<STAGES;i++) {
        PAL[32+i]=MUTED;
#ifdef GBA_BIS_ONLY
        if(i<BIS_WAIT)continue;
        unsigned j=i-BIS_WAIT;
        for(int y=127;y<135;y++)for(int x=12+(int)j*24;x<32+(int)j*24;x++)
            pixel(x,y,32+i);
#else
        for(int y=127;y<135;y++)for(int x=12+(int)i*4;x<15+(int)i*4;x++)
            pixel(x,y,32+i);
#endif
    }
    text(12,144,"A RESTART    B STOP",2,1);
#endif
}
static void status(unsigned stage)
{
#ifndef GBA_DUPLEX
#ifdef GBA_BIS_ONLY
    unsigned group=stage>=BIS_END?7:stage-BIS_WAIT;
#else
    unsigned group=(stage<=CJ||stage==CI)?0:stage<=INFO_A1?1:stage<=UP_JA?2:
                   stage<=UP_SBAR2?3:stage<=UP_SBAR3?4:stage<=B1D?5:(stage==DATA||stage==UP_DATA)?6:7;
#endif
    for(unsigned i=0;i<8;i++)PAL[10+i]=i==group?ACTIVE:i<group?FINISHED:MUTED;
    for(unsigned i=0;i<STAGES;i++)PAL[32+i]=i==stage?ACTIVE:i<stage?FINISHED:MUTED;

#endif
    DEBUG.stage=stage;
}
#ifdef GBA_NEGOTIATE
__attribute__((section(".romtext"),noinline))
#endif
static void reset(void)
{
    demo_reset(&tones);
    DEBUG.produced=0; DEBUG.crc=UINT32_C(2166136261);
    DEBUG.peak=0; DEBUG.deadline_misses=0; DEBUG.repeats++;
    DEBUG.cycles_total=0;DEBUG.blocks=0;DEBUG.cycles_max=0;
    DEBUG.ui_updates=0;DEBUG.left_level=0;DEBUG.right_level=0;DEBUG.cpu_percent=0;
#ifdef GBA_DUPLEX
    meter_left=meter_right=meter_blocks=meter_cycles=0;
    shown_left=shown_right=shown_cpu=shown_pct=0;panel_pending=2;receiver_pending=1;
    name_stage[0]=name_stage[1]=STAGES+1;name_pos[0]=name_pos[1]=name_row[0]=name_row[1]=0;

#endif
    DEBUG.source_symbols=0; DEBUG.source_crc=tones.source_crc;
    DEBUG.up_symbols=0;DEBUG.up_crc=tones.up_crc;DEBUG.dil_crc=tones.dil_crc;DEBUG.overlap=0;
    status(tones.stage);
}
void gba_main(void)
{
    IME=0; TM0C=0; TM1C=0; TM2C=0;
    DEBUG.magic=UINT32_C(0x42415544); DEBUG.repeats=0;
    draw(); reset();
    SOUND_X=0x80; SOUND_BIAS=0x200;
    /* Direct Sound A, both speakers, full volume, timer 0, FIFO reset. */
#ifdef GBA_DUPLEX
    /* FIFO A = caller (left), FIFO B = answerer (right), both timer 0. */
    SOUND_H=0x9a0c;
    FIFO_B=0; FIFO_B=0; FIFO_B=0; FIFO_B=0;
#else
    SOUND_H=0x0b04;
#endif
    FIFO_A=0; FIFO_A=0; FIFO_A=0; FIFO_A=0;
    /* 16.777216 MHz / 2048 = 8192 Hz; timer 1 cascades every four samples.
     * IRQ flag is polled with IME disabled; one packed word per tick.
     * The FIFO's initial 16 zero samples are the only queued audio. */
    IF=TIMER1_BIT;
    TM0D=(uint16_t)-2048; TM1D=(uint16_t)-4; TM1C=0xc4; TM0C=0x80;
    TM2D=0;TM2C=0x80; /* free-running cycle counter */
    unsigned previous_keys=0;
    for(;;) {
        while(!(IF&TIMER1_BIT)) {}
        IF=TIMER1_BIT;
        uint16_t began=TM2D;
        unsigned active=tones.stage!=DONE;
        uint32_t word=0,crc=DEBUG.crc,produced=DEBUG.produced;
        unsigned left_peak=0;
#ifdef GBA_DUPLEX
        uint32_t word_b=0;unsigned right_peak=0;
#endif
        for(unsigned k=0;k<4;k++) {
            int8_t x=0,y=0;
            if(tones.stage!=DONE) {
                demo_next(&tones,&x,&y);

                crc=(crc^(uint8_t)x)*UINT32_C(16777619);
                produced++;
                unsigned peak=(unsigned)(x<0?-(int)x:x);
                if(peak>left_peak)left_peak=peak;
#ifdef GBA_DUPLEX
                crc=(crc^(uint8_t)y)*UINT32_C(16777619);
                peak=(unsigned)(y<0?-(int)y:y);
                if(peak>right_peak)right_peak=peak;
#endif
            }
            word|=(uint32_t)(uint8_t)x<<(8*k);
#ifdef GBA_DUPLEX
            word_b|=(uint32_t)(uint8_t)y<<(8*k);
#endif
        }
        /* Batch slow EWRAM telemetry writes once per four-sample FIFO word. */
        DEBUG.crc=crc;DEBUG.produced=produced;
#ifdef GBA_DUPLEX
        if(left_peak>meter_left)meter_left=left_peak;
        if(right_peak>meter_right)meter_right=right_peak;
        if(right_peak>left_peak)left_peak=right_peak;
#endif
        if(left_peak>DEBUG.peak)DEBUG.peak=left_peak;
        FIFO_A=word;
#ifdef GBA_DUPLEX
        FIFO_B=word_b;DEBUG.overlap=tones.overlap_samples;
#endif
        DEBUG.source_symbols=tones.source_symbols; DEBUG.source_crc=tones.source_crc;
        DEBUG.up_symbols=tones.up_symbols;DEBUG.up_crc=tones.up_crc;DEBUG.dil_crc=tones.dil_crc;
        if(tones.stage!=DEBUG.stage) status(tones.stage);
        unsigned keys=(~KEYINPUT)&3;
#ifdef GBA_NEGOTIATE
        /* Hold L/R to mute only the corresponding receiver, not speaker
         * audio. Useful for demonstrating closed-loop failure. */
        unsigned held=(~KEYINPUT)&0x300;
        tones.mute=((held>>9)&1)|((held>>7)&2);
#endif
        if((keys&1) && !(previous_keys&1)) reset();
        if((keys&2) && !(previous_keys&2)) { tones.stage=DONE; status(DONE); }
        previous_keys=keys;
        /* Refresh 32 times/sec, and defer palette writes when the audio
         * block is already expensive. 2048 CPU cycles is a safe UI reserve. */
#ifdef GBA_DUPLEX
        if(meter_blocks==64){
            shown_left=(meter_left*12+127)>>7;shown_right=(meter_right*12+127)>>7;
            shown_cpu=(meter_cycles*20+262144)>>19;
            shown_pct=(meter_cycles*100+262144)>>19;
            if(shown_cpu>20)shown_cpu=20;
            if(shown_pct>100)shown_pct=100;
            meter_left=meter_right=meter_blocks=meter_cycles=0;
            panel_pending=2;receiver_pending=1;
        }
        #ifdef GBA_NEGOTIATE
        if(panel_pending&&(uint16_t)(TM2D-began)<6400){if(panel_pending==2)panel_levels();else panel_cpu();panel_pending--;}
#else
        if(panel_pending&&(uint16_t)(TM2D-began)<6144){if(panel_pending==2)panel_levels();else panel_cpu();panel_pending--;}
#endif
        else if(receiver_pending&&(uint16_t)(TM2D-began)<5500){
            receiver_panel_update();receiver_pending=0;
        }else if((uint16_t)(TM2D-began)<7000)signal_update();
#endif
        uint32_t elapsed=(uint16_t)(TM2D-began);
#ifdef GBA_DUPLEX
        meter_cycles+=elapsed;meter_blocks++;
#endif
        if(active){DEBUG.cycles_total+=elapsed;DEBUG.blocks++;
            if(elapsed>DEBUG.cycles_max)DEBUG.cycles_max=elapsed;}
        if(IF&TIMER1_BIT) DEBUG.deadline_misses++;
    }
}
