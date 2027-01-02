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
#define IE REG16(0x04000200)
#define IF REG16(0x04000202)
#define IME REG16(0x04000208)
#define TIMER1_BIT 0x10
#define DMA1S REG32(0x040000bc)
#define DMA1D REG32(0x040000c0)
#define DMA1C REG32(0x040000c4)
#define DMA2S REG32(0x040000c8)
#define DMA2D REG32(0x040000cc)
#define DMA2C REG32(0x040000d0)
#define DMA1_BIT 0x0200
#define DMA2_BIT 0x0400
#define FIFO_DMA_CONTROL 0xf6400004u /* enable, IRQ, special timing, 32-bit, repeat, fixed destination */
#ifdef GBA_DUPLEX
#define FIFO_DMA_BITS (DMA1_BIT|DMA2_BIT)
#else
#define FIFO_DMA_BITS DMA1_BIT
#endif
/* Two 64-sample banks per channel, in four 16-byte DMA quanta.
 * Source advances in hardware; re-arm only at the end of a bank. */
#ifdef GBA_AUDIO_DMA
typedef struct {uint32_t magic,bursts,cycles,peak,rearms,halt_calls,halt_cycles,halt_mode;} dma_debug_t;
#define DMADEBUG (*(volatile dma_debug_t *)0x02000400)
static volatile uint32_t dma_audio[2][2][16] __attribute__((aligned(4),section(".ewram")));
static __attribute__((section(".romtext"),noinline)) void dma_arm(unsigned bank) {
    DMA1C=0;DMA1S=(uint32_t)(uintptr_t)dma_audio[bank][0];DMA1D=0x040000a0;DMA1C=FIFO_DMA_CONTROL;
#ifdef GBA_DUPLEX
    DMA2C=0;DMA2S=(uint32_t)(uintptr_t)dma_audio[bank][1];DMA2D=0x040000a4;DMA2C=FIFO_DMA_CONTROL;
#endif
}
#ifdef GBA_DMA_HALT
/* BIOS Halt stops the ARM core, not the timers or DMA controller. IME and
 * CPSR.I remain masked: IE & IF wakes Halt without dispatching an IRQ.
 * Wake on the last (lowest priority) DMA lane; still verify both flags. */
#ifdef GBA_DUPLEX
#define DMA_WAKE_BIT DMA2_BIT
#else
#define DMA_WAKE_BIT DMA1_BIT
#endif
static __attribute__((section(".romtext"),noinline)) void dma_wait(unsigned active,uint16_t batch_began) {
    unsigned calls=0,cycles=0;
    while((IF&FIFO_DMA_BITS)!=FIFO_DMA_BITS) {
        /* Near the deadline, poll instead of entering BIOS across a DMA edge. */
        if(!(IF&DMA_WAKE_BIT)&&(uint16_t)(TM2D-batch_began)<31000) {
            uint16_t before=TM2D;
            __asm__ volatile("swi 0x020000" ::: "r0","r1","r2","r3","cc","memory");
            cycles+=(uint16_t)(TM2D-before);calls++;
        }
    }
    if(active){DMADEBUG.halt_calls+=calls;DMADEBUG.halt_cycles+=cycles;}
}
#endif
static __attribute__((section(".romtext"),noinline)) unsigned dma_start(void) {
    unsigned dma_bank=0;
    /* Prime two known silent bursts before arming the first live buffer.
     * This also handles an immediate refill request on the first timer tick. */
    for(unsigned i=0;i<8;i++){dma_audio[0][0][i]=0;dma_audio[0][1][i]=0;}
    IF=FIFO_DMA_BITS;dma_arm(dma_bank);
    TM0D=(uint16_t)-2048;TM0C=0x80;
    for(unsigned i=0;i<2;i++){
        while((IF&FIFO_DMA_BITS)!=FIFO_DMA_BITS) {}
        IF=FIFO_DMA_BITS;
    }
    dma_bank^=1;dma_arm(dma_bank);
#ifdef GBA_DMA_HALT
    IE=DMA_WAKE_BIT;
#endif
    return dma_bank;
}
#endif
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
#ifdef GBA_NEGOTIATE
    uint32_t ui_page,selected_profile,menu_profile,menu_signal,menu_item,lab_signal,lab_loops,logged_frames,log_events,logged_tx_frames;
    uint32_t cp_mask,cp_failed,cp_body[3],cp_logged;
    uint32_t overlay_state,overlay_words,overlay_capacity;
    uint32_t up_b1_good,up_b1_bad,up_good,up_bad,up_hash,up_recent,up_failed,up_queue_peak,up_pending;
    uint32_t up_bits_frames,up_bits_bytes,up_bits_bad,up_bits_trellis_bad,up_bits_flags,up_bits_hash,up_bits_recent;
    uint32_t up_hdlc_frames,up_hdlc_bytes,up_hdlc_bad,up_hdlc_hash,up_hdlc_logged;
    uint32_t up_tx_prepared,up_tx_missed,overlay_code_source;
    uint32_t up_dec_peak,up_dec_pending;
    uint32_t ui_refresh_mode,ui_dsp_priority;
#endif
} debug_t;
#define DEBUG (*(volatile debug_t *)0x02000000)
static demo_t tones;
#ifdef GBA_DUPLEX
#define TX_SOURCE tones.answer.m
#define TX_UP tones.caller.m
#else
#define TX_SOURCE tones
#define TX_UP tones
#endif
#ifdef GBA_DUPLEX
static unsigned meter_left,meter_right,meter_blocks,meter_cycles;
static unsigned shown_left,shown_right,shown_cpu,shown_pct;
static unsigned panel_pending,receiver_pending;
#ifdef GBA_NEGOTIATE
static unsigned tx_prepared_done;
enum {REFRESH_AUTO,REFRESH_NORMAL,REFRESH_DSP};
static unsigned ui_mode,ui_priority,ui_ticks;
#endif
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
#if !defined(GBA_NEGOTIATE) || defined(GBA_AUDIO_DMA)
__attribute__((section(".romtext")))
#endif
__attribute__((noinline)) static void signal_row(unsigned lane,unsigned pos,char ch,unsigned row)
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
#if !defined(GBA_NEGOTIATE) || defined(GBA_AUDIO_DMA)
__attribute__((section(".romtext")))
#endif
__attribute__((noinline)) static void signal_update(void)
{
    unsigned now[2]={lane_stage(&tones.caller),lane_stage(&tones.answer)};
    if(tones.stage==DONE)now[0]=now[1]=STAGES;
    for(unsigned lane=0;lane<2;lane++){
        if(now[lane]!=name_stage[lane]){
            name_stage[lane]=now[lane];name_pos[lane]=name_row[lane]=0;
            if(lane)DEBUG.tx_right_stage=now[lane]==STAGES?DONE:now[lane];
            else DEBUG.tx_left_stage=now[lane]==STAGES?DONE:now[lane];
        }
#if defined(GBA_NEGOTIATE) && defined(GBA_AUDIO_DMA)
        if(name_pos[lane]==19){name_pos[lane]=name_row[lane]=0;}
#endif
        if(name_pos[lane]<18){
            const char *name=now[lane]==STAGES?"ON HOOK":now[lane]==DONE?"SILENCE":
                now[lane]==UP_DATA?"31K TX LIVE":stage_name[now[lane]];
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
__attribute__((section(".romtext"),noinline)) static void receiver_panel_update(void)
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
    DEBUG.cp_mask=tones.cp_mask;DEBUG.cp_failed=tones.cp_failed;
    DEBUG.overlay_state=tones_overlay_state;DEBUG.overlay_words=tones_overlay_words;
    DEBUG.overlay_capacity=tones_overlay_capacity();DEBUG.overlay_code_source=tones_overlay_code_addr();
    if(tones.up_qam_active){
        DEBUG.up_b1_good=tones.up_qam.b1_good;DEBUG.up_b1_bad=tones.up_qam.b1_bad;
        DEBUG.up_good=tones.up_qam.good;DEBUG.up_bad=tones.up_qam.bad;
        DEBUG.up_hash=tones.up_qam.hash;DEBUG.up_recent=tones.up_qam.recent;
        DEBUG.up_failed=tones.up_qam.failed;DEBUG.up_queue_peak=up_queue.peak;DEBUG.up_pending=up_queue.write-up_queue.read;
        DEBUG.up_bits_frames=tones.up_qam.bits.frames;DEBUG.up_bits_bytes=tones.up_qam.bits.bytes;DEBUG.up_bits_bad=tones.up_qam.bits.bad;DEBUG.up_bits_trellis_bad=tones.up_qam.bits.trellis_bad;DEBUG.up_bits_flags=tones.up_qam.bits.flags;DEBUG.up_bits_hash=tones.up_qam.bits.hash;DEBUG.up_bits_recent=tones.up_qam.bits.recent;
        DEBUG.up_hdlc_frames=tones.up_qam.bits.hdlc.frames;DEBUG.up_hdlc_bytes=tones.up_qam.bits.hdlc.bytes;DEBUG.up_hdlc_bad=tones.up_qam.bits.hdlc.bad;DEBUG.up_hdlc_hash=tones.up_qam.bits.hdlc.hash;
        DEBUG.up_tx_prepared=tones_up_prepared();DEBUG.up_tx_missed=tones_up_missed();
        DEBUG.up_dec_peak=tones.up_qam.dec_peak;DEBUG.up_dec_pending=tones.up_qam.dec_write-tones.up_qam.dec_read;
    }else {DEBUG.up_hdlc_frames=DEBUG.up_hdlc_bytes=DEBUG.up_hdlc_bad=DEBUG.up_hdlc_hash=0;DEBUG.up_bits_frames=DEBUG.up_bits_bytes=DEBUG.up_bits_bad=DEBUG.up_bits_trellis_bad=DEBUG.up_bits_flags=DEBUG.up_bits_hash=DEBUG.up_bits_recent=0;DEBUG.up_b1_good=DEBUG.up_b1_bad=DEBUG.up_good=DEBUG.up_bad=DEBUG.up_hash=DEBUG.up_recent=DEBUG.up_failed=DEBUG.up_queue_peak=DEBUG.up_pending=0;}
    for(unsigned k=0;k<3;k++)DEBUG.cp_body[k]=tones.cp_body[k];
    DEBUG.ja_frames=tones.ja_frames;DEBUG.ja_bad=tones.ja_bad;DEBUG.ja_hash=tones.ja_hash;PAL[151]=tones.ja_frames?LIT_L:DIM;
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
    PAL[3]=(tones.v8_result==2||tones.info_failed||tones.probe_failed||tones.sync_failed||tones.primary_failed||tones.down_failed||tones.cp_failed||(tones.up_qam_active&&tones.up_qam.failed)||DEBUG.p4_failed||DEBUG.data_failed)?RGB(31,3,3):RGB(31,23,8);
    PAL[124]=(tones.v8_result==2||tones.info_failed||tones.probe_failed||tones.sync_failed||tones.primary_failed||tones.down_failed||tones.cp_failed||(tones.up_qam_active&&tones.up_qam.failed)||DEBUG.p4_failed||DEBUG.data_failed)?RGB(31,3,3):PAL[0];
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
    text(8,141,"A DIAL B STOP L/R MUTE",2,1);
    text(8,151,"START MENU SELECT LOG",2,1);
    PAL[152]=DIM;text(150,151,"DSP PRIORITY",152,1);
    text(184,145,"TIMEOUT",124,1);
#else
    text(8,145,"A RESTART    B STOP",2,1);
#endif
}
#endif
#ifdef GBA_NEGOTIATE
/* Original bitmap wordmark: wide lettering over a vertical blue gradient. */
__attribute__((section(".romtext"),noinline)) static void logo(int x,int y,int w,int h,int sx,int sy,unsigned page)
{
    for(int j=0,g=0,err=0;j<h;j++){
        unsigned c=160+g; volatile uint16_t *v=VRAM+page*0x5000+(y+j)*120+x/2;
        for(int i=0;i<w/2;i++)v[i]=c|(c<<8);
        err+=15;if(err>=h-1){err-=h-1;g++;}
    }
    const char *name="BAUD MODEM";
    int xx=x+(w-10*6*sx)/2,yy=y+(h-7*sy)/2;
    for(;*name;name++,xx+=6*sx){
        unsigned c=*name-32;
        for(int i=0;i<5;i++)for(int j=0;j<7;j++)if(font5x7[c][i]&(1u<<j))
            for(int a=0;a<sx;a++)for(int b=0;b<sy;b++){
                int px=xx+i*sx+a,py=yy+j*sy+b;
                volatile uint16_t *v=VRAM+page*0x5000+py*120+px/2;
                unsigned old=*v;*v=(px&1)?((old&255)|256):((old&0xff00)|1);
            }
    }
}
__attribute__((section(".romtext"),noinline)) static void intro_logo(void)
{
    DISPCNT=0x0404; REG16(0x04000020)=0x100;REG16(0x04000026)=0x100;
    PAL[0]=RGB(1,3,5);PAL[1]=RGB(25,31,31);
    for(unsigned i=0;i<16;i++)PAL[160+i]=RGB(1+i/3,4+i,10+i);
    for(unsigned frame=0;frame<5;frame++){
        unsigned pg=(frame+1)&1;
        for(unsigned i=0;i<240*160/2;i++)VRAM[pg*0x5000+i]=0;
        int h=64-(int)frame*12,y=48-(int)frame*11;
        int x=frame<2?2:8;
        logo(x,y,240-2*x,h,3,frame<2?3:frame<4?2:1,pg);
        /* Show the completed hidden page at VBlank. */
        for(unsigned hold=0;hold<(frame==0?12u:3u);hold++){
            while(REG16(0x04000006)>=160){}
            while(REG16(0x04000006)<160){}
            DISPCNT=0x0404|(pg<<4);
        }
    }
}
#endif
__attribute__((section(".romtext"),noinline)) static void draw(void)
{
    DISPCNT=0x0404; REG16(0x04000020)=0x100; REG16(0x04000026)=0x100;
    for(unsigned i=0;i<240*160/2;i++) VRAM[i]=0;
    PAL[0]=RGB(1,3,5); PAL[1]=RGB(18,31,25); PAL[2]=RGB(13,20,23);
    PAL[3]=RGB(31,23,8);
#ifdef GBA_DUPLEX
    #ifdef GBA_NEGOTIATE
    logo(8,3,224,16,3,1,0);
    #else
    text(8,4,"BAUD MODEM",1,2);
    #endif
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
#ifdef GBA_NEGOTIATE
    tones_overlay_reset();
#endif
    demo_reset(&tones);
#ifdef GBA_AUDIO_DMA
    DMADEBUG.magic=0x444d4131;DMADEBUG.bursts=DMADEBUG.cycles=DMADEBUG.peak=DMADEBUG.rearms=0;
#ifdef GBA_DMA_HALT
    DMADEBUG.halt_calls=DMADEBUG.halt_cycles=0;DMADEBUG.halt_mode=1;
#else
    DMADEBUG.halt_mode=0;
#endif
#endif
    DEBUG.produced=0; DEBUG.crc=UINT32_C(2166136261);
    DEBUG.peak=0; DEBUG.deadline_misses=0; DEBUG.repeats++;
    DEBUG.cycles_total=0;DEBUG.blocks=0;DEBUG.cycles_max=0;
    DEBUG.ui_updates=0;DEBUG.left_level=0;DEBUG.right_level=0;DEBUG.cpu_percent=0;
#ifdef GBA_DUPLEX
    meter_left=meter_right=meter_blocks=meter_cycles=0;
    shown_left=shown_right=shown_cpu=shown_pct=0;panel_pending=2;receiver_pending=1;
#ifdef GBA_NEGOTIATE
    tx_prepared_done=0;ui_ticks=0;
#endif
    name_stage[0]=name_stage[1]=STAGES+1;name_pos[0]=name_pos[1]=name_row[0]=name_row[1]=0;

#endif
    DEBUG.source_symbols=0; DEBUG.source_crc=TX_SOURCE.source_crc;
    DEBUG.up_symbols=0;DEBUG.up_crc=TX_UP.up_crc;DEBUG.dil_crc=TX_SOURCE.dil_crc;DEBUG.overlap=0;
    status(tones.stage);
}
#ifdef GBA_NEGOTIATE
#include "dil_profiles.h"
#include "aux_font_rows.h"
#include "tx_frame_log.h"
#define UI_COLD __attribute__((section(".romtext"),noinline))
enum {UI_PANEL,UI_LOG,UI_MENU};
typedef struct {char text[40];uint8_t ink;} ui_line;
typedef struct {
    struct {unsigned kind,code,value;} log[256];
    ui_line rows[20];
    unsigned page,head,count,scroll,selected,profile,signal,lab,lab_pos,lab_len;
    unsigned cursor,lane[2],rx[16],pending,row_ready,render_row,render_part,dirty;
} ui_t;
static ui_t ui __attribute__((section(".ewram")));
static const char hexes[] __attribute__((section(".romsymbols")))="0123456789ABCDEF";
static UI_COLD void line(ui_line *l,const char *s,unsigned ink)
{
    unsigned i=0;while(i<40&&*s)l->text[i++]=*s++;
    while(i<40)l->text[i++]=' ';
    l->ink=ink;
}
static UI_COLD void addhex(ui_line *l,unsigned at,uint32_t value,unsigned digits)
{
    for(unsigned n=0;n<digits;n++){l->text[at+digits-n-1]=hexes[value&15];value>>=4;}
}
static UI_COLD void event(unsigned kind,unsigned code,uint32_t value)
{
    ui.log[ui.head].kind=kind;ui.log[ui.head].code=code;ui.log[ui.head].value=value;
    ui.head=(ui.head+1)&255;if(ui.count<256)ui.count++;DEBUG.log_events++;
    if(ui.scroll&&ui.scroll<ui.count)ui.scroll++;
    if(ui.page==UI_LOG)ui.dirty=1;
}
static UI_COLD void append_tx(unsigned lane,unsigned stage){event(lane,stage,0);}
static UI_COLD void ui_reset(void)
{
    ui.head=ui.count=ui.scroll=0;DEBUG.log_events=DEBUG.logged_frames=DEBUG.logged_tx_frames=DEBUG.up_hdlc_logged=0;ui.lab=ui.lab_pos=0;ui.lane[0]=ui.lane[1]=STAGES;
    for(unsigned i=0;i<16;i++)ui.rx[i]=0;
    DEBUG.cp_mask=DEBUG.cp_failed=DEBUG.cp_logged=0;for(unsigned i=0;i<3;i++)DEBUG.cp_body[i]=0;
    event(3,0,0);
}
static UI_COLD unsigned log_scan(void)
{
    unsigned l=lane_stage(&tones.caller),r=lane_stage(&tones.answer);
    if(ui.lab)return 0;
    if(l!=ui.lane[0]){append_tx(0,l);ui.lane[0]=l;return 1;}
    if(r!=ui.lane[1]){append_tx(1,r);ui.lane[1]=r;return 1;}
    /* The source cursor advances only when the actual mapper consumes
     * those groups. Do not display a queued frame before its final DS0. */
    unsigned tx=DEBUG.logged_tx_frames;
    if(tones.data_active&&tones.data.mode&&tx<50&&tx<=ui.rx[9]){
        unsigned pos=tones.answer.m.flag_pos;
        if(tones.answer.m.stage==DATA&&tones.answer.m.dframe_pos<6){unsigned partial=6+6*tones.answer.m.dframe_pos;if(pos>=partial)pos-=partial;}
        if(pos>=tx_frame_end[tx]){event(4,tx,tx_frame_tail[tx]);DEBUG.logged_tx_frames=tx+1;return 1;}
    }
    unsigned f[16]={tones.rx_low.ci,tones.rx_low.cm,tones.rx_high.jm,tones.rx_low.cj,
        tones.info_mask,tones.primary_mask,tones.ja_frames,tones.down_mask,
        tones.p4_active?tones.p4.mask:0,tones.data_active?tones.data.frames:0,
        tones.probe_mask,tones.sync_mask,tones.cp_mask,
        tones.up_qam_active?tones.up_qam.good>>10:0,tones.up_qam_active&&tones.up_qam.b1_good==26?26:0,tones.up_qam_active?tones.up_qam.bits.hdlc.frames:0};
    for(unsigned n=0;n<16;n++)if(f[n]!=ui.rx[n]){
        uint32_t v=f[n];
        if(n==4){
            for(unsigned k=0;k<4;k++)if((f[n]&~ui.rx[n])&(1u<<k)){event(2,12+k,tones.info_prefix[k]);ui.rx[n]|=1u<<k;return 1;}
        }
        if(n==12){for(unsigned k=0;k<3;k++)if((f[n]&~ui.rx[n])&(1u<<k)){event(2,16+k,tones.cp_body[k]);ui.rx[n]|=1u<<k;DEBUG.cp_logged=ui.rx[n];return 1;}}
        if(n==13){event(2,19,tones.up_qam.recent);ui.rx[n]=f[n];return 1;}
        if(n==14){event(2,20,f[n]);ui.rx[n]=f[n];return 1;}
        if(n==15){event(2,21,up_hdlc_log[ui.rx[n]&31]);ui.rx[n]++;DEBUG.up_hdlc_logged=ui.rx[n];return 1;}
        if(n==0)v=tones.rx_low.last_ci;
        if(n==1||n==2){const uint8_t *a=n==1?tones.rx_low.last_menu:tones.rx_high.last_menu;v=(a[4]<<24)|(a[5]<<16)|(a[6]<<8)|a[7];}
        if(n==9){v=gba_payload_log[ui.rx[n]&63];f[n]=ui.rx[n]+1;}
        event(2,n,v);
        ui.rx[n]=f[n];if(n==9)DEBUG.logged_frames=f[n];return 1;
    }
    return 0;
}
static const char *const menu_titles[] __attribute__((section(".romsymbols")))={"DIL PROFILE","RUN FULL CALL","SIGNAL TO LOOP","RUN SIGNAL LOOP","UI REFRESH"};
static UI_COLD void row_build(unsigned n)
{
    ui_line *l=&ui.rows[n];
    if(ui.page==UI_MENU){
        if(n==0)line(l,"BAUD MODEM / LAB MENU",1);
        else if(n==2)line(l,"UP/DOWN ITEM  LEFT/RIGHT CHANGE",2);
        else if(n==4||n==7||n==10||n==13||n==16){
            unsigned i=n==4?0:n==7?1:n==10?2:n==13?3:4;
            line(l,menu_titles[i],ui.selected==i?5:1);
            l->text[28]=ui.selected==i?'<':' ';
        }else if(n==5)line(l,dil_profiles[ui.profile].name,5);
        else if(n==8)line(l,"A - APPLY PROFILE AND DIAL",2);
        else if(n==11)line(l,stage_name[ui.signal],5);
        else if(n==14)line(l,"A START TX-ONLY / B STOP",2);
        else if(n==17)line(l,ui_mode==REFRESH_AUTO?"AUTO / LOAD BASED":ui_mode==REFRESH_NORMAL?"NORMAL / 32 HZ":"DSP PRIORITY / 4 HZ",5);
        else if(n==18)line(l,"START BACK  SELECT LOG",1);
        else line(l,"",2);
    }else{
        if(n==0)line(l,ui.lab?"BAUD MODEM / TX SIGNAL LOOP":"BAUD MODEM / LIVE TX AND RX LOG",1);
        else if(n==1)line(l,ui.lab?stage_name[ui.signal]:"RX = DEMODULATED  DET = MEASURED",2);
        else if(n==18)line(l,"UP/DOWN SCROLL  SELECT PANEL",2);
        else if(n==19)line(l,"START MENU  A DIAL  B STOP",1);
        else {
            unsigned available=ui.count>ui.scroll?ui.count-ui.scroll:0;
            unsigned count=available<16?available:16;
            if(n-2<count){
                unsigned at=(ui.head+256-ui.scroll-count+n-2)&255;
                unsigned kind=ui.log[at].kind,code=ui.log[at].code;
                if(kind<2){
                    line(l,kind?"TX R ":"TX L ",kind?5:1);
                    const char *t=code==DONE?"SILENCE":stage_name[code];
                    for(unsigned i=5;i<29&&*t;i++)l->text[i]=*t++;
                }else if(kind==2){
    static const char *const names[] __attribute__((section(".romsymbols")))={
        "RX CI BYTE","RX CM LAST 4 BYTES","RX JM LAST 4 BYTES","RX CJ COUNT",
        "RX INFO CRC-VALID MASK","RX PP/TRN MASK","RX JA REPEATS","RX DOWN TRAIN/DIL MASK",
        "RX PHASE 4 MASK","RX HDLC LAST PAYLOAD BYTES","DET PROBE MASK","DET SYNC MASK",
        "RX INFO0A FIRST 4 BYTES","RX INFO0D FIRST 4 BYTES","RX INFO1A FIRST 4 BYTES","RX INFO1D FIRST 4 BYTES",
        "RX CPT MASK/HEADER","RX CP MASK/HEADER","RX CP PRIME MASK/HEADER",
        "RX UP IQ (Q:I)","RX UP B1 GOOD","RX UP HDLC PAYLOAD TAIL"};
                    line(l,names[code],code==10||code==11?2:5);
                    addhex(l,30,ui.log[at].value,code==1||code==2||code==9||code>=12?8:4);
                }else if(kind==4){line(l,"TX HDLC LAST PAYLOAD BYTES",1);addhex(l,30,ui.log[at].value,8);}
                else line(l,"DET NEW SIMULATED CALL",2);
            }else line(l,"",2);
        }
    }
}
/* Page 1 is independent of the live panel. Draw five characters per slice,
 * never redraw the whole screen inside an audio deadline. */
static UI_COLD unsigned aux_step(void)
{
    if(!ui.page)return 0;
    /* In priority mode stop repainting an unchanged complete page.
     * New events or input mark it dirty; finish an in-flight pass. */
    if(!ui.render_row&&!ui.render_part&&!ui.row_ready){
        if(ui_priority&&!ui.dirty)return 0;
        ui.dirty=0;
    }
    unsigned row=ui.render_row,part=ui.render_part,yy=row&7;
    if(!part&&!yy&&!ui.row_ready){row_build(row>>3);ui.row_ready=1;return 1;}
    const ui_line *l=&ui.rows[row>>3];
    volatile uint16_t *v=VRAM+0x5000+row*120+part*15;
    for(unsigned j=0;j<5;j++){
        unsigned c=(unsigned char)l->text[part*5+j];
        if(c<32||c>90)c=32;
        unsigned bits=aux_font_rows[(c-32)*8+yy],ink=l->ink;
        *v++=((bits&1)?ink:0)|((bits&2)?ink<<8:0);
        *v++=((bits&4)?ink:0)|((bits&8)?ink<<8:0);
        *v++=(bits&16)?ink:0;
    }
    if(++ui.render_part==8){ui.render_part=0;if(++ui.render_row==160)ui.render_row=0;if(!(ui.render_row&7))ui.row_ready=0;}
    return 1;
}
static UI_COLD void ui_show(unsigned page)
{
    ui.page=page;ui.cursor=ui.row_ready=ui.render_row=ui.render_part=0;ui.dirty=1;DISPCNT=0x0404|(page?0x10:0);
    DEBUG.ui_page=page;
}
static UI_COLD void lab_begin(void)
{
    reset();ui_reset();ui.lab=1;ui.lab_pos=0;tones.stage=ui.signal;
    tones_reset(&tones.caller.m);tones_enter(&tones.caller.m,ui.signal);
    ui.lab_len=stage_samples[ui.signal];
    const dil_profile_t *p=&dil_profiles[dil_selection];
    if(ui.signal==DIL)ui.lab_len=(p->samples*128+124)/125;
    if(ui.signal==UP_JA)ui.lab_len=(p->ja_n*p->ja_reps/2*RATE+3199)/3200;
    if(ui.signal==UP_TRN)ui.lab_len=(p->up_trn*RATE+3199)/3200;
    if(ui.signal==TRN1D)ui.lab_len=(p->trn1*128+124)/125;
    if(ui.signal==JD)ui.lab_len=(p->jd_reps*72*128+124)/125;
    DEBUG.lab_signal=ui.signal;DEBUG.lab_loops=0;
    append_tx(0,ui.signal);ui_show(UI_LOG);
}
static UI_COLD void lab_sample(int8_t *l,int8_t *r)
{
    if(ui.lab_pos==ui.lab_len){
        tones_reset(&tones.caller.m);tones_enter(&tones.caller.m,ui.signal);
        ui.lab_pos=0;DEBUG.lab_loops++;
    }
    int8_t x=tones_render(&tones.caller.m);
    *l=x;*r=x;ui.lab_pos++;
}
/* AUTO uses hysteresis around 80% and proactively prioritizes the
 * simultaneous data phase. Manual modes remain available. */
static UI_COLD void refresh_policy(void)
{
    unsigned old=ui_priority;
    if(ui_mode==REFRESH_DSP)ui_priority=1;
    else if(ui_mode==REFRESH_NORMAL)ui_priority=0;
    else if(tones.stage==UP_DATA||shown_pct>=82)ui_priority=1;
    else if(shown_pct<=72)ui_priority=0;
    DEBUG.ui_refresh_mode=ui_mode;DEBUG.ui_dsp_priority=ui_priority;
    PAL[152]=ui_priority?LIT_L:DIM;
    if(old!=ui_priority||!ui_priority||!(ui_ticks&7))panel_pending=2;
    ui_ticks++;
}
static UI_COLD void refresh_change(int dir)
{
    ui_mode=(ui_mode+3+dir)%3;refresh_policy();ui.dirty=1;
}
#ifdef GBA_AUDIO_DMA
#include "data_label_rows.h"
/* Update a complete 108-pixel row for each active data label.  Four
 * mode-4 pixels per word; this costs much less than 18 tiny glyph calls. */
static UI_COLD void fast_data_label(void)
{
    for(unsigned lane=0;lane<2;lane++){
        unsigned stage=lane?DATA:UP_DATA;
        if(lane_stage(lane?&tones.answer:&tones.caller)!=stage)continue;
        if(name_stage[lane]!=stage||name_pos[lane]!=18){
            if(name_stage[lane]!=stage||name_pos[lane]!=19){
                name_stage[lane]=stage;name_pos[lane]=19;name_row[lane]=0;
            }
            unsigned row=name_row[lane];
            const uint32_t *src=data_label_rows[lane][row];
            volatile uint32_t *dst=(volatile uint32_t*)(VRAM+(103+row)*120+4+lane*60);
            for(unsigned k=0;k<27;k++)dst[k]=src[k];
            if(++name_row[lane]==7){name_row[lane]=0;name_pos[lane]=18;}
            if(lane)DEBUG.tx_right_stage=stage;else DEBUG.tx_left_stage=stage;
            return;
        }
    }
}
#endif
#ifdef GBA_AUDIO_DMA
/* Give the DSP first refusal on spare cycles. Rendering is still
 * chunked, and log collection catches up when there is headroom. */
static UI_COLD void ui_priority_step(uint16_t begin)
{
    for(unsigned i=0;i<(ui.page==UI_MENU?4u:2u)&&(uint16_t)(TM2D-begin)<27000;i++){
        if(panel_pending){if(panel_pending==2)panel_levels();else panel_cpu();panel_pending--;}
        else if(ui.pending)ui.pending=log_scan();
        else if(ui.page){if(!aux_step())break;}
        else if(tones.stage==UP_DATA&&
                (name_stage[0]!=UP_DATA||name_stage[1]!=DATA||name_pos[0]!=18||name_pos[1]!=18))fast_data_label();
        else if(name_pos[0]!=18||name_pos[1]!=18||
                name_stage[0]!=(tones.stage==DONE?STAGES:lane_stage(&tones.caller))||
                name_stage[1]!=(tones.stage==DONE?STAGES:lane_stage(&tones.answer)))signal_update();
        else break;
    }
}
#endif
static UI_COLD void ui_keys(unsigned edge)
{
    if(edge&8){ui_show(ui.page==UI_MENU?UI_PANEL:UI_MENU);return;}
    if(edge&4){ui_show(ui.page==UI_LOG?UI_PANEL:UI_LOG);return;}
    if(ui.page==UI_MENU){
        if(edge&64)ui.selected=ui.selected?ui.selected-1:4;
        if(edge&128)ui.selected=ui.selected==4?0:ui.selected+1;
        if(edge&48){
            int d=edge&16?1:-1;
            if(ui.selected==0)ui.profile=(ui.profile+5+d)%5;
            if(ui.selected==4)refresh_change(d);
            if(ui.selected==2){
                int n=(int)ui.signal+d;if(n<0)n=DONE-1;if(n>=DONE)n=0;ui.signal=n;
                while(!stage_samples[ui.signal]){n=(int)ui.signal+d;if(n<0)n=DONE-1;if(n>=DONE)n=0;ui.signal=n;}
            }
        }
        if(edge&2)ui_show(UI_PANEL);
        if((edge&1)&&ui.selected==4)refresh_change(1);
        else if(edge&1){
            dil_selection=ui.profile;DEBUG.selected_profile=dil_selection;
            if(ui.selected==2||ui.selected==3)lab_begin();
            else {reset();ui_reset();ui_show(UI_PANEL);}
        }
        ui.cursor=ui.row_ready=ui.render_row=ui.render_part=0;ui.dirty=1;DEBUG.menu_profile=ui.profile;DEBUG.menu_signal=ui.signal;DEBUG.menu_item=ui.selected;return;
    }
    if(ui.page==UI_PANEL&&(edge&48)){refresh_change(edge&16?1:-1);return;}
    if(ui.page==UI_LOG){
        if((edge&64)&&ui.scroll+1<ui.count)ui.scroll++;
        if((edge&128)&&ui.scroll)ui.scroll--;
        if(edge&192){ui.cursor=ui.row_ready=ui.render_row=ui.render_part=0;ui.dirty=1;}
    }
    if(edge&1){reset();ui_reset();}
    if(edge&2){ui.lab=0;tones.stage=DONE;status(DONE);}
}
#endif

void gba_main(void)
{
    IME=0; TM0C=0; TM1C=0; TM2C=0;
    DEBUG.magic=0; DEBUG.repeats=0;
    #ifdef GBA_NEGOTIATE
    intro_logo();
    ui.page=ui.cursor=ui.selected=ui.render_row=ui.render_part=ui.row_ready=0;ui.dirty=1;ui.profile=4;ui.signal=DIL;
    DEBUG.ui_page=0;DEBUG.selected_profile=DEBUG.menu_profile=4;DEBUG.menu_signal=DIL;
    ui_mode=REFRESH_AUTO;ui_priority=0;DEBUG.ui_refresh_mode=ui_mode;DEBUG.ui_dsp_priority=0;
    for(unsigned i=0;i<240*160/2;i++)VRAM[0x5000+i]=0;
#endif
    draw(); reset();
#ifdef GBA_NEGOTIATE
    ui_reset();
#endif
    DEBUG.magic=UINT32_C(0x42415544);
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
#ifdef GBA_AUDIO_DMA
    FIFO_A=0; FIFO_A=0; FIFO_A=0; FIFO_A=0;
#ifdef GBA_DUPLEX
    FIFO_B=0; FIFO_B=0; FIFO_B=0; FIFO_B=0;
#endif
    unsigned dma_bank=dma_start(),dma_slot=0;
#else
    /* 16.777216 MHz / 2048 = 8192 Hz; timer 1 cascades every four samples.
     * IRQ flag is polled with IME disabled; one packed word per tick.
     * The FIFO's initial 16 zero samples are the only queued audio. */
    IF=TIMER1_BIT;
    TM0D=(uint16_t)-2048; TM1D=(uint16_t)-4; TM1C=0xc4; TM0C=0x80;
#endif
    TM2D=0;TM2C=0x80; /* free-running cycle counter */
    unsigned previous_keys=0;
#ifdef GBA_AUDIO_DMA
    uint16_t batch_began=TM2D;
#endif
    for(;;) {
#ifdef GBA_AUDIO_DMA
        uint32_t crc=DEBUG.crc,produced=DEBUG.produced,peak_block=DEBUG.peak;
        uint32_t sum_cycles=0,active_blocks=0,max_cycles=DEBUG.cycles_max;
        for(unsigned dma_word=0;dma_word<4;dma_word++){
#else
        while(!(IF&TIMER1_BIT)) {}
        IF=TIMER1_BIT;
#endif
        uint16_t began=TM2D;
        unsigned active=tones.stage!=DONE;
        uint32_t word=0;
#ifndef GBA_AUDIO_DMA
        uint32_t crc=DEBUG.crc,produced=DEBUG.produced;
#endif
        unsigned left_peak=0;
#ifdef GBA_DUPLEX
        uint32_t word_b=0;unsigned right_peak=0;
#endif
        for(unsigned k=0;k<4;k++) {
            int8_t x=0,y=0;
            if(tones.stage!=DONE) {
                #ifdef GBA_NEGOTIATE
                if(ui.lab)lab_sample(&x,&y);else
#endif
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
        /* DMA builds accumulate telemetry across all four FIFO words. */
        DEBUG.produced=produced; /* precise four-sample clock for receiver controls */
#ifdef GBA_NEGOTIATE
        if(tones_overlay_state-1<2)
            tones_overlay_tick();
#endif
#ifndef GBA_AUDIO_DMA
        DEBUG.crc=crc;
#endif
#ifdef GBA_DUPLEX
        if(left_peak>meter_left)meter_left=left_peak;
        if(right_peak>meter_right)meter_right=right_peak;
        if(right_peak>left_peak)left_peak=right_peak;
#endif
#ifdef GBA_AUDIO_DMA
        if(left_peak>peak_block)peak_block=left_peak;
        dma_audio[dma_bank][0][dma_slot+dma_word]=word;
#ifdef GBA_DUPLEX
        dma_audio[dma_bank][1][dma_slot+dma_word]=word_b;
#endif
#else
        if(left_peak>DEBUG.peak)DEBUG.peak=left_peak;
        FIFO_A=word;
#ifdef GBA_DUPLEX
        FIFO_B=word_b;
#endif
#endif
#ifndef GBA_AUDIO_DMA
#ifdef GBA_DUPLEX
        DEBUG.overlap=tones.overlap_samples;
#endif
        DEBUG.source_symbols=TX_SOURCE.source_symbols; DEBUG.source_crc=TX_SOURCE.source_crc;
        DEBUG.up_symbols=TX_UP.up_symbols;DEBUG.up_crc=TX_UP.up_crc;DEBUG.dil_crc=TX_SOURCE.dil_crc;
        if(tones.stage!=DEBUG.stage) status(tones.stage);
        #ifdef GBA_NEGOTIATE
        unsigned keys=(~KEYINPUT)&255;
#else
        unsigned keys=(~KEYINPUT)&3;
#endif
#ifdef GBA_NEGOTIATE
        /* Hold L/R to mute only the corresponding receiver, not speaker
         * audio. Useful for demonstrating closed-loop failure. */
        unsigned held=(~KEYINPUT)&0x300;
        tones.mute=((held>>9)&1)|((held>>7)&2);
#endif
#ifdef GBA_NEGOTIATE
        unsigned edge=keys&~previous_keys;
        if(edge)ui_keys(edge);
#else
        if((keys&1) && !(previous_keys&1)) reset();
        if((keys&2) && !(previous_keys&2)) { tones.stage=DONE; status(DONE); }
#endif
        previous_keys=keys;
#endif
#if defined(GBA_AUDIO_DMA) && defined(GBA_NEGOTIATE)
        unsigned held=(~KEYINPUT)&0x300;
        tones.mute=((held>>9)&1)|((held>>7)&2);
#endif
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
#ifdef GBA_NEGOTIATE
            refresh_policy();receiver_pending=1;
#else
            panel_pending=2;receiver_pending=1;
#endif
        }
        #ifdef GBA_NEGOTIATE
        /* The brief Sd/Sd-bar overlap shares the primary TX and sync RX
         * budget. Leave the panel/log pending until that boundary passes. */
#ifdef GBA_AUDIO_DMA
        if(ui_priority){
            if(receiver_pending&&(uint16_t)(TM2D-began)<3000)goto update_receiver;
        }else
#endif
        if(tones.stage==SD||tones.stage==SD_BAR
#if defined(GBA_AUDIO_DMA)
            ||(tones.stage!=DONE&&up_queue.write-up_queue.read>96)
#endif
#ifndef GBA_AUDIO_DMA
            ||tones.stage==UP_CPT||tones.stage==UP_CP||tones.stage==UP_CPA
            ||tones.stage==UP_B1||tones.stage==B1D||(tones.stage==UP_DATA&&tones.caller.m.pos<256)
#endif
            ){}
        else if(panel_pending&&(uint16_t)(TM2D-began)<6100){if(panel_pending==2)panel_levels();else panel_cpu();panel_pending--;}
#else
        if(panel_pending&&(uint16_t)(TM2D-began)<6144){if(panel_pending==2)panel_levels();else panel_cpu();panel_pending--;}
#endif
        else if(receiver_pending&&(uint16_t)(TM2D-began)<3000){
#if defined(GBA_NEGOTIATE) && defined(GBA_AUDIO_DMA)
            update_receiver:
#endif
            receiver_panel_update();receiver_pending=0;
#ifdef GBA_NEGOTIATE
            ui.pending=1;
#endif
        }
#ifdef GBA_NEGOTIATE
        else if(ui.pending&&(uint16_t)(TM2D-began)<3800){ui.pending=log_scan();}
        else if(ui.page&&(uint16_t)(TM2D-began)<2300)aux_step();
#endif
        else if(
#ifdef GBA_NEGOTIATE
            !(tones.t<tones.fast_end&&name_stage[0]==UP_DATA&&name_stage[1]==DATA&&name_pos[0]>=18&&name_pos[1]>=18)&&
#endif
            (uint16_t)(TM2D-began)<
#if defined(GBA_NEGOTIATE) && !defined(GBA_AUDIO_DMA)
            6200
#else
            6200
#endif
            )signal_update();
#endif
#ifdef GBA_NEGOTIATE
        unsigned lag=up_queue.write-up_queue.read;
        if(lag>up_queue.peak)up_queue.peak=lag;
#endif
#if defined(GBA_NEGOTIATE) && !defined(GBA_AUDIO_DMA)
        if(tones.stage!=DONE&&!tx_prepared_done){
            while((uint16_t)(TM2D-began)<4700&&tones_prep_up(&tones.caller.m)){}
            tx_prepared_done=tones_up_prepared()>=UP_DATA_N/8;
        }
        while(up_queue.read!=up_queue.write&&(uint16_t)(TM2D-began)<((tones.up_qam.symbol>=88&&tones.up_qam.symbol<92)?4000:5800)&&tones.stage!=DONE)
            if(!duplex_drain_up(&tones))break;
        unsigned dlag=tones.up_qam.dec_write-tones.up_qam.dec_read;
        if(dlag>tones.up_qam.dec_peak)tones.up_qam.dec_peak=dlag;
        while((uint16_t)(TM2D-began)<(tones.up_qam.bits.work<5?5900:5700)&&tones.stage!=DONE)
            if(!up_qam_drain_decision(&tones.up_qam))break;
#endif
        uint32_t elapsed=(uint16_t)(TM2D-began);
#ifdef GBA_DUPLEX
        meter_cycles+=elapsed;meter_blocks++;
#endif
#ifdef GBA_AUDIO_DMA
        if(active){sum_cycles+=elapsed;active_blocks++;if(elapsed>max_cycles)max_cycles=elapsed;}
        }
#ifdef GBA_NEGOTIATE
        /* DMA owns the actual 16-sample deadline. Use leftover batch
         * time to demodulate the queued upstream waveform, after audio. */
        if(tones.stage!=DONE&&(up_queue.read!=up_queue.write||tones.up_qam.dec_read!=tones.up_qam.dec_write||tones.up_qam.bits.work||
            tones.caller.m.stage<=CJ||tones.caller.m.stage==CI||tones.caller.m.stage==UP_B1||tones.caller.m.stage==UP_DATA)){
            unsigned drain_start=TM2D;
            if(!tx_prepared_done&&(tones.caller.m.stage<=CJ||tones.caller.m.stage==CI||tones.caller.m.stage==UP_B1||tones.caller.m.stage==UP_DATA)){
                while((uint16_t)(TM2D-batch_began)<(tones.caller.m.stage==UP_B1||tones.caller.m.stage==UP_DATA?29900:28000)&&tones_prep_up(&tones.caller.m)){}
                tx_prepared_done=tones_up_prepared()>=UP_DATA_N/8;
            }
            if(up_queue.write-up_queue.read<=96&&(uint16_t)(TM2D-batch_began)<28200){
                if(ui_priority&&tones.stage==UP_DATA&&
                    (name_stage[0]!=UP_DATA||name_stage[1]!=DATA||name_pos[0]!=18||name_pos[1]!=18))fast_data_label();
                else if(!ui_priority&&(name_pos[0]!=18||name_pos[1]!=18))signal_update();
            }
            while(up_queue.read!=up_queue.write&&(uint16_t)(TM2D-batch_began)<((tones.up_qam.symbol<88||tones.up_qam.symbol>=92)?31000:29900)&&tones.stage!=DONE)
                if(!duplex_drain_up(&tones))break;
            unsigned dlag=tones.up_qam.dec_write-tones.up_qam.dec_read;
            if(dlag>tones.up_qam.dec_peak)tones.up_qam.dec_peak=dlag;
            while((uint16_t)(TM2D-batch_began)<31000&&tones.stage!=DONE)
                if(!up_qam_drain_decision(&tones.up_qam))break;
            unsigned used=(uint16_t)(TM2D-drain_start);
            meter_cycles+=used;sum_cycles+=used;
        }
#endif
#ifdef GBA_NEGOTIATE
        if(ui_priority&&(uint16_t)(TM2D-batch_began)<27000){
            unsigned ui_began=TM2D;ui_priority_step(batch_began);
            unsigned used=(uint16_t)(TM2D-ui_began);meter_cycles+=used;sum_cycles+=used;
        }
#endif
        DEBUG.crc=crc;DEBUG.peak=peak_block;
        DEBUG.cycles_total+=sum_cycles;DEBUG.blocks+=active_blocks;DEBUG.cycles_max=max_cycles;
#ifdef GBA_DUPLEX
        DEBUG.overlap=tones.overlap_samples;
#endif
        DEBUG.source_symbols=TX_SOURCE.source_symbols; DEBUG.source_crc=TX_SOURCE.source_crc;
        DEBUG.up_symbols=TX_UP.up_symbols;DEBUG.up_crc=TX_UP.up_crc;DEBUG.dil_crc=TX_SOURCE.dil_crc;
        if(tones.stage!=DEBUG.stage) status(tones.stage);
        #ifdef GBA_NEGOTIATE
        unsigned keys=(~KEYINPUT)&255;
#else
        unsigned keys=(~KEYINPUT)&3;
#endif
#ifdef GBA_NEGOTIATE
        unsigned edge=keys&~previous_keys;
        if(edge)ui_keys(edge);
#else
        if((keys&1) && !(previous_keys&1)) reset();
        if((keys&2) && !(previous_keys&2)) { tones.stage=DONE; status(DONE); }
#endif
        previous_keys=keys;
        if(active_blocks){
            unsigned cycles=(uint16_t)(TM2D-batch_began);
            DMADEBUG.bursts++;DMADEBUG.cycles+=cycles;
            if(cycles>DMADEBUG.peak)DMADEBUG.peak=cycles;
        }
        /* If the transfer occurred before all four words were produced,
         * record the missed hardware deadline. Both channels share timer 0. */
        if(IF&FIFO_DMA_BITS) DEBUG.deadline_misses++;
#ifdef GBA_DMA_HALT
        dma_wait(active_blocks,batch_began);
#else
        while((IF&FIFO_DMA_BITS)!=FIFO_DMA_BITS) {}
#endif
        batch_began=TM2D;IF=FIFO_DMA_BITS;
        dma_slot+=4;
        if(dma_slot==16){dma_slot=0;dma_bank^=1;dma_arm(dma_bank);if(active_blocks)DMADEBUG.rearms++;}

#else
        if(active){DEBUG.cycles_total+=elapsed;DEBUG.blocks++;
            if(elapsed>DEBUG.cycles_max)DEBUG.cycles_max=elapsed;}
        if(IF&TIMER1_BIT) DEBUG.deadline_misses++;
#endif
    }
}
