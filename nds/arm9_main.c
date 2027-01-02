#include "nds_shared.h"
#include "duplex_call.h"
#include "dil_profiles.h"
#include "up_payload_expect.h"
#include "protocol_fixture.h"

#include "data_payload.h"
#include "font5x7.h"

#define C(r,g,b) (0x8000u|(r)|((g)<<5)|((b)<<10))
#define BG C(2,4,9)
#define CARD C(4,8,15)
#define WHITE C(28,30,31)
#define MUTED C(15,20,24)
#define AQUA C(5,30,24)
#define AMBER C(31,22,5)
#define RED C(31,7,8)
static volatile uint16_t *const top=(volatile uint16_t *)0x06000000;
static volatile uint16_t *const bottom=(volatile uint16_t *)0x06200000;
static duplex_call_t call;
static unsigned active,key_old,peak_l,peak_r,profile=4,draw_at;
static uint32_t write_pos,work_ticks,work_max,blocks;
static unsigned tx_prepared,stage_last=STAGES;
/* DS division peripheral accepts signed 64-bit values. Zero-extend
 * both unsigned 32-bit operands, matching the helper ABI exactly. */
unsigned __aeabi_uidiv(unsigned n,unsigned d){
    if(!d)return 0;
    REG16(0x04000280)=2;REG32(0x04000290)=n;REG32(0x04000294)=0;
    REG32(0x04000298)=d;REG32(0x0400029c)=0;
    while(REG16(0x04000280)&0x8000){}
    return REG32(0x040002a0);
}
static inline void fence(void){uint32_t z=0;__asm__ volatile("mcr p15,0,%0,c7,c10,4"::"r"(z):"memory");}
void *memset(void *p,int v,unsigned n){unsigned char *b=p;while(n--)*b++=(unsigned char)v;return p;}
void *memcpy(void *p,const void *q,unsigned n){unsigned char *d=p;const unsigned char *s=q;while(n--)*d++=*s++;return p;}
void __aeabi_memclr(void *p,unsigned n){memset(p,0,n);}
void __aeabi_memclr4(void *p,unsigned n){memset(p,0,n);}
void __aeabi_memcpy(void *p,const void *q,unsigned n){memcpy(p,q,n);}
void __aeabi_memcpy4(void *p,const void *q,unsigned n){memcpy(p,q,n);}
static void rect(volatile uint16_t *v,unsigned x,unsigned y,unsigned w,unsigned h,uint16_t color){
    for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++)v[(y+j)*256+x+i]=color;
}
static void text(volatile uint16_t *v,unsigned x,unsigned y,const char *s,uint16_t fg,unsigned scale){
    for(;*s&&x+5*scale<256;s++,x+=6*scale){
        unsigned c=(unsigned char)*s;if(c>='a'&&c<='z')c-=32;
        if(c<32||c>90)c=32;
        for(unsigned i=0;i<5;i++)for(unsigned j=0;j<7;j++)
            if(font5x7[c-32][i]&(1u<<j))rect(v,x+i*scale,y+j*scale,scale,scale,fg);
    }
}
static void val(volatile uint16_t *v,unsigned x,unsigned y,unsigned n,uint16_t fg){
    char b[11];unsigned k=0; /* no general runtime divide required (constant 10) */
    do{b[k++]=(char)('0'+n%10);n/=10;}while(n);
    for(unsigned i=0;i<k/2;i++){char z=b[i];b[i]=b[k-1-i];b[k-1-i]=z;}b[k]=0;text(v,x,y,b,fg,1);
}
static void hex(volatile uint16_t *v,unsigned x,unsigned y,uint32_t n,uint16_t fg){
    char b[9];for(unsigned i=0;i<8;i++)b[i]="0123456789ABCDEF"[(n>>(28-4*i))&15];b[8]=0;text(v,x,y,b,fg,1);
}
static void init_bg(unsigned base){
    REG32(base)=0x00010405; /* mode 5, BG2, graphics display */
    REG16(base+0x0c)=0x4084; /* 256x256 direct-colour extended bitmap */
    REG16(base+0x20)=256;REG16(base+0x22)=0;REG16(base+0x24)=0;REG16(base+0x26)=256;
    REG32(base+0x28)=0;REG32(base+0x2c)=0;
}
static void screen_init(void){
    REG16(0x04000304)=0x8203; /* LCDs and both 2D engines; no 3D */
    REG8(0x04000240)=0x81; /* A = main BG */
    REG8(0x04000242)=0x84; /* C = sub BG */
    init_bg(0x04000000);init_bg(0x04001000);
    rect(top,0,0,256,192,BG);rect(bottom,0,0,256,192,BG);
    for(unsigned y=0;y<32;y++)rect(top,0,y,256,1,C(2,y/3+3,y/2+12));
    text(top,10,8,"BAUD MODEM",WHITE,2);text(top,10,24,"NATIVE DS   ARM9 DSP / ARM7 AUDIO",WHITE,1);
    rect(top,6,39,244,144,CARD);
    text(top,12,46,"V.90 LOCAL LOOP",AQUA,1);
    text(top,12,65,"CALLER TX",MUTED,1);text(top,12,85,"ANSWER TX",MUTED,1);
    text(top,12,121,"V8 INFO PROBE SYNC DIL CP DATA",MUTED,1);
    text(top,12,155,"A DIAL   B HANGUP   L R PROFILE",WHITE,1);
    text(bottom,10,8,"DEMODULATED DATA",AQUA,2);
    text(bottom,10,27,"CRC VALID FRAMES / LAST 4 RX BYTES",MUTED,1);
    rect(bottom,6,40,244,144,CARD);
}
static void draw(void){
    rect(top,12,56,232,8,CARD);text(top,12,56,dil_profiles[profile].name,WHITE,1);
    rect(top,90,65,150,7,CARD);text(top,90,65,active||SH.passed?stage_name[call.caller.m.stage]:"IDLE",WHITE,1);
    rect(top,90,85,150,7,CARD);text(top,90,85,active||SH.passed?stage_name[call.answer.m.stage]:"IDLE",WHITE,1);
    rect(top,12,75,228,5,BG);rect(top,12,75,peak_l>127?228:peak_l*228/127,5,AQUA);
    rect(top,12,95,228,5,BG);rect(top,12,95,peak_r>127?228:peak_r*228/127,5,AMBER);
    rect(top,12,110,228,5,BG);
    if(call.end){unsigned p=call.t>=call.end?228:call.t*228/call.end;rect(top,12,110,p,5,AQUA);}
    unsigned checks[]={SH.v8==1,SH.info==15,SH.probe==15,SH.sync==15,SH.down==15,SH.cp==7,SH.data==3};
    unsigned xx[]={12,30,59,94,124,148,166};
    for(unsigned i=0;i<7;i++)rect(top,xx[i],132,13,4,checks[i]?AQUA:MUTED);
    rect(top,12,143,232,8,CARD);
    text(top,12,143,active?"CALL ACTIVE":SH.passed?"CALL VERIFIED":SH.errors?"CALL FAILED":"READY",SH.errors?RED:AQUA,1);
    rect(top,12,170,232,8,CARD);text(top,12,170,"AUDIO MISSES",MUTED,1);val(top,93,170,SH.underruns,SH.underruns?RED:WHITE);
    text(top,124,170,"DSP PEAK",MUTED,1);val(top,179,170,work_max*100/2045,WHITE);text(top,204,170,"PCT",MUTED,1);
    /* RX frame history is populated only by both real HDLC decoders. */
    rect(bottom,12,45,232,132,CARD);
    text(bottom,12,45,"UPSTREAM   FRAMES",AMBER,1);val(bottom,135,45,SH.up_frames,WHITE);
    text(bottom,12,55,"BYTES",MUTED,1);val(bottom,54,55,SH.up_bytes,WHITE);
    text(bottom,112,55,"HASH",MUTED,1);hex(bottom,145,55,SH.up_hash,WHITE);
    for(unsigned i=0;i<3&&i<SH.up_frames;i++){unsigned n=SH.up_frames-i-1;val(bottom,12,68+i*10,n+1,MUTED);hex(bottom,44,68+i*10,up_hdlc_log[n&31],AMBER);}
    text(bottom,12,104,"DOWNSTREAM FRAMES",AQUA,1);val(bottom,135,104,SH.down_frames,WHITE);
    text(bottom,12,114,"BYTES",MUTED,1);val(bottom,54,114,SH.down_bytes,WHITE);
    text(bottom,112,114,"HASH",MUTED,1);hex(bottom,145,114,SH.down_hash,WHITE);
    for(unsigned i=0;i<3&&i<SH.down_frames;i++){unsigned n=SH.down_frames-i-1;val(bottom,12,126+i*10,n+1,MUTED);hex(bottom,44,126+i*10,gba_payload_log[n&63],AQUA);}
    text(bottom,12,167,SH.passed?"BOTH PAYLOADS VERIFIED":"LIVE RX / NO RECORDED AUDIO",SH.passed?AQUA:MUTED,1);
    peak_l=peak_r=0;
}
static void reset_call(void){
    dil_selection=profile;tones_overlay_reset();tones_overlay_state=0;
    duplex_reset(&call);SH.passed=SH.errors=0;SH.samples=0;SH.audio_hash=2166136261u;
    SH.profile=profile;SH.calls++;SH.up_frames=SH.up_bytes=SH.up_hash=SH.down_frames=SH.down_bytes=SH.down_hash=0;
    SH.v8=SH.info=SH.probe=SH.sync=SH.primary=SH.down=SH.cp=SH.p4=SH.data=0;
    work_ticks=work_max=blocks=0;tx_prepared=0;active=1;stage_last=STAGES;
}
static void stats(void){
    SH.stage=call.stage;SH.samples=call.t;SH.v8=call.v8_result;SH.info=call.info_mask;SH.probe=call.probe_mask;SH.sync=call.sync_mask;
    SH.primary=call.primary_mask;SH.down=call.down_mask;SH.cp=call.cp_mask;SH.p4=call.p4_active?call.p4.mask:0;SH.data=call.data_mask;
    if(call.up_qam_active){SH.up_frames=call.up_qam.bits.hdlc.frames;SH.up_bytes=call.up_qam.bits.hdlc.bytes;SH.up_hash=call.up_qam.bits.hdlc.hash;}
    if(call.data_active){SH.down_frames=call.data.frames;SH.down_bytes=call.data.bytes;SH.down_hash=call.data.byte_hash;}
    SH.tx_missed=tones_up_missed();SH.queue_peak=up_queue.peak;
    SH.work_ticks=work_ticks;SH.work_max=work_max;SH.blocks=blocks;
}
static void process_block(unsigned n){
    unsigned was_active=active;uint16_t start=REG16(0x04000100);
    uint32_t hash=SH.audio_hash;
    for(unsigned i=0;i<n;i++){
        int8_t l=0,r=0;
        if(active){
            if(!tx_prepared){for(unsigned k=0;k<8;k++)if(!tones_prep_up(&call.caller.m))break;tx_prepared=tones_up_prepared()>=UP_DATA_N/8;}
            duplex_next(&call,&l,&r);
            unsigned lag=up_queue.write-up_queue.read;if(lag>up_queue.peak)up_queue.peak=lag;
            while(up_queue.read!=up_queue.write&&duplex_drain_up(&call)){}
            while(up_qam_drain_decision(&call.up_qam)){}
            hash=(hash^(uint8_t)l)*16777619u;hash=(hash^(uint8_t)r)*16777619u;
            if(call.stage==DONE){
                active=0;stats();
                SH.passed=(SH.up_frames==UP_PAYLOAD_FRAMES&&SH.up_bytes==UP_PAYLOAD_BYTES&&SH.up_hash==UP_PAYLOAD_HASH
                    &&SH.down_frames==DATA_PAYLOAD_FRAMES&&SH.down_bytes==DATA_PAYLOAD_BYTES&&SH.down_hash==DATA_PAYLOAD_HASH
                    &&SH.data==3&&!call.up_qam.failed&&!SH.tx_missed);
                SH.errors=!SH.passed;
            }
        }
        unsigned a=l<0?-l:l,b=r<0?-r:r;if(a>peak_l)peak_l=a;if(b>peak_r)peak_r=b;
        unsigned idx=(write_pos+i)&(NDS_RING-1);SH.left[idx]=l;SH.right[idx]=r;
    }
    uint16_t elapsed=(uint16_t)(REG16(0x04000100)-start);
    if(was_active){work_ticks+=elapsed;blocks++;if(elapsed>work_max)work_max=elapsed;}
    write_pos+=n;SH.audio_hash=hash;stats();fence();SH.write=write_pos;
}
void nds_main(void){
    REG32(0x04000208)=0;
    memset((void *)&SH,0,sizeof SH);SH.magic=NDS_MAGIC;fence();
    /* Count ARM9 bus-clock ticks with /64, ~524 kHz on NTR. */
    REG16(0x04000102)=0;REG16(0x04000100)=0;REG16(0x04000102)=0x81;
    screen_init();reset_call();
    while(write_pos<NDS_LEAD)process_block(32);
    SH.ready=1;fence();draw();
    for(;;){
        uint32_t read=SH.read;
        if(SH.playing&&(int32_t)(read-write_pos)>0){
            SH.underruns++;write_pos=read;SH.write=read;
        }
        while((int32_t)(write_pos-SH.read)<(int32_t)NDS_LEAD)process_block(32);
        unsigned keys=(~REG16(0x04000130))&0x3ffu,pressed=keys&~key_old;key_old=keys;
        if(pressed&2){active=0;SH.passed=0;call.stage=DONE;}
        if(!active&&(pressed&(1u<<9))){profile=(profile+4)%5;SH.profile=profile;}
        if(!active&&(pressed&(1u<<8))){profile=(profile+1)%5;SH.profile=profile;}
        if((pressed&1)&&!active){reset_call();}
        if((active&&read-draw_at>=1024)||stage_last!=call.stage||pressed){draw();draw_at=read;stage_last=call.stage;}
    }
}
