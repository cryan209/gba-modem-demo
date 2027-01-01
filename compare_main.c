/* Front panel for the comparison player and interactive internal V.32bis line. */
#include "compare_audio.h"
#ifdef GBA_V32_LIVE
#include "v32_live.h"
#define compare_t v32_live_t
#define compare_start v32_live_start
#define compare_next v32_live_next
#endif
#include "font5x7.h"
#define R16(a) (*(volatile uint16_t *)(a))
#define R32(a) (*(volatile uint32_t *)(a))
#define PAL ((volatile uint16_t *)0x05000000)
#define VRAM ((volatile uint16_t *)0x06000000)
#define RGB(r,g,b) ((r)|((g)<<5)|((b)<<10))
#define GREEN RGB(6,31,22)
#define AMBER RGB(31,23,8)
#define DIM RGB(8,12,14)
#define INK RGB(20,26,27)
#define TIMER1_BIT 0x10
#define DBG ((volatile uint32_t *)0x02000000)
static compare_t call;
static unsigned mode;
#ifndef GBA_V32_LIVE
static unsigned info_view,info_row,info_dirty,info_front,info_shown;
#define INFO_TILEMAP ((volatile uint16_t *)(0x0600f000u+((info_front^1u)<<11)))
#define INFO_TILEFONT ((volatile uint32_t *)0x0600c000)
#define INFO_TEXT_BANK 15
#define INFO_RX_BANK 14
#define INFO_DIM_BANK 12
__attribute__((section(".romtext"),noinline)) static void info_tiles_init(void){
    for(unsigned i=0;i<59;i++)for(unsigned y=0;y<8;y++){
        uint32_t bits=0;
        for(unsigned x=0;x<5;x++)if(y<7&&(font5x7[i][x]&(1u<<y)))bits|=1u<<(4*x);
        INFO_TILEFONT[i*8+y]=bits;
    }
    for(unsigned i=0;i<2*32*32;i++)((volatile uint16_t *)0x0600f000)[i]=0;
    PAL[16*INFO_TEXT_BANK+1]=INK;PAL[16*INFO_RX_BANK+1]=AMBER;PAL[16*INFO_DIM_BANK+1]=RGB(9,22,31);
    R16(0x04000008)=(3u<<2)|(30u<<8);R16(0x04000010)=R16(0x04000012)=0;
}
__attribute__((noinline)) static void info_tile_line(unsigned row,const char *str,unsigned bank){
    unsigned j=0;
    for(;j<30&&str[j];j++){
        unsigned c=(uint8_t)str[j];INFO_TILEMAP[row*32+j]=(bank<<12)|(c>=32&&c<=90?c-32:0);
    }
    for(;j<30;j++)INFO_TILEMAP[row*32+j]=0;
}
static void info_view_toggle(void){
    info_view^=1;DBG[12]=info_view;info_dirty=1;info_row=0;
    if(!info_view)R16(0x04000000)=0x0404;
}
static char *info_copy(char *p,const char *s){while(*s)*p++=*s++;return p;}
__attribute__((noinline)) static void info_ui_step(void){
    if(!info_view)return;
    if(!info_dirty&&info_shown!=call.info.mask){info_dirty=1;info_row=0;}
    if(!info_dirty)return;
    unsigned row=info_row++;
    if(row==0){info_shown=call.info.mask;info_tile_line(row,"CAPTURE RX - PHASE 2 INFO",INFO_TEXT_BANK);}
    else if(row==1)info_tile_line(row,"C CALLER  A ANSWER SOURCE",INFO_DIM_BANK);
    else if(row>=3&&row<15&&mode){
        unsigned n=(row-3)/3,line=(row-3)%3,valid=(info_shown>>n)&1;
        const info_event_t *e=&call.info.event[n];
        static const char *const v34_labels[]={"C INFO0","A INFO0","C INFO1C","A INFO1A"};
        static const char *const v90_labels[]={"C INFO0A","A INFO0D","C INFO1A","A INFO1D"};
        char out[31],*p=out;
        if(line==0){
            p=info_copy(p,(mode==1?v34_labels:v90_labels)[n]);
            p=info_copy(p,valid?" CRC OK ":" NO FRAME");
            if(valid){unsigned t=e->stamp/800;*p++='0'+t/10;*p++='.';*p++='0'+t%10;*p++='S';}
        }else if(line==1&&valid){
            static const char hex[]="0123456789ABCDEF";
            for(unsigned j=0;j<(e->length-16+7)/8;j++){
                *p++=hex[e->body[j]>>4];*p++=hex[e->body[j]&15];
            }
        }
        *p=0;info_tile_line(row,out,valid?INFO_RX_BANK:INFO_DIM_BANK);
    }else if(row==3&&!mode)info_tile_line(row,"V.32BIS - USE LIVE ROM",INFO_TEXT_BANK);
    else if(row==16)info_tile_line(row,"DECODED BODY + CRC HEX",INFO_DIM_BANK);
    else if(row==17)info_tile_line(row,"PLAYBACK, NOT LIVE CALL",INFO_TEXT_BANK);
    else if(row==18)info_tile_line(row,"L/R MUTE RX ONLY   A PLAY",INFO_TEXT_BANK);
    else if(row==19)info_tile_line(row,"SELECT BACK   UP/DOWN MODE",INFO_TEXT_BANK);
    else info_tile_line(row,"",INFO_TEXT_BANK);
    if(info_row>=20){info_front^=1;R16(0x04000008)=(3u<<2)|((30u+info_front)<<8);R16(0x04000000)=0x0100;info_dirty=0;info_row=0;}
}
__attribute__((noinline)) static void info_publish(void){
    for(unsigned n=0;n<INFO_GROUPS;n++){
        const info_event_t *e=&call.info.event[n];
        unsigned base=16+n*5;
        unsigned valid=(call.info.mask>>n)&1;
        DBG[base]=valid?e->stamp:0;DBG[base+1]=valid?e->length:0;
        for(unsigned j=0;j<3;j++){
            const uint8_t *p=e->body+j*4;
            DBG[base+2+j]=valid?((uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24)):0;
        }
    }
    DBG[11]=call.info.mask;
}
#endif
#ifdef GBA_V32_LIVE
static unsigned pattern,view,menu_choice,scroll,ui_row,ui_dirty,ui_total,ui_first,ui_visible,tile_front;
static unsigned number_step,meter_snap_l,meter_snap_r,published_state,snapshot_pending,phase_pending;
enum { VIEW_PANEL, VIEW_LOG, VIEW_MENU };
#define TILEMAP ((volatile uint16_t *)(0x0600f000u+((tile_front^1u)<<11)))
#define TILEFONT ((volatile uint32_t *)0x0600c000)
#define MODE_LOOP 192
#define T_DET 12
#define T_TX 13
#define T_RX 14
#define T_TEXT 15
static const char *const mode_name[V32_MODES]={
    "AUTO TRACE CALL","HOLD LIVE CALL","CI V.21 LOW","ANSAM 2100 HZ","CM / JM V.21",
    "CJ V.21 LOW","A/C AND AC","S SYNCHRONIZATION","S-BAR SYNC","TRN QPSK",
    "RATE R WORDS","E RATE WORD","B1 ALL ONES","DATA 128 QAM RX"};
static const char *const trace_name[]={"CI","CM","JM","CJ","DTE","QAM","ANS","AC","A/C","S","T4","R","E","B1","LOSS","RESTART"};
/* Mode-0 text tiles occupy otherwise unused VRAM. The full front-panel
 * bitmap is preserved when switching screens; no large timed blits. */
__attribute__((section(".romtext"),noinline)) static void init_tiles(void){
    for(unsigned i=0;i<59;i++)for(unsigned y=0;y<8;y++){
        uint32_t bits=0;
        for(unsigned x=0;x<5;x++)if(y<7&&(font5x7[i][x]&(1u<<y)))bits|=1u<<(4*x);
        TILEFONT[i*8+y]=bits;
    }
    for(unsigned i=0;i<2*32*32;i++)((volatile uint16_t *)0x0600f000)[i]=0;
    PAL[16*T_TX+1]=GREEN;PAL[16*T_RX+1]=AMBER;PAL[16*T_TEXT+1]=INK;PAL[16*T_DET+1]=RGB(9,22,31);
    R16(0x04000008)=(3u<<2)|(30u<<8);R16(0x04000010)=R16(0x04000012)=0;
}
static void tile_line(unsigned row,const char *str,unsigned bank){
    unsigned j=0;
    for(;j<30&&str[j];j++){
        unsigned c=(uint8_t)str[j];TILEMAP[row*32+j]=(bank<<12)|(c>=32&&c<=90?c-32:0);
    }
    for(;j<30;j++)TILEMAP[row*32+j]=0;
}
static void show_view(unsigned v){
    view=v;DBG[42]=v;ui_dirty=1;ui_row=0;
    if(v==VIEW_PANEL)R16(0x04000000)=0x0404;
}
static char *append(char *p,const char *s){while(*s)*p++=*s++;return p;}
static char *hexbyte(char *p,unsigned x){
    static const char h[]="0123456789ABCDEF";*p++=h[x>>4&15];*p++=h[x&15];return p;
}
static void log_line(unsigned row,unsigned absolute){
    unsigned first=call.trace_total-call.trace_count;
    if(absolute<first||absolute>=call.trace_total){tile_line(row,"",T_TEXT);return;}
    const v32_trace_event_t *e=v32_trace_get(&call,absolute-first);
    char line[31],*p=line;
    unsigned d=((e->stamp>>13)*10+((e->stamp&8191)*10>>13))%10000;
    *p++='0'+d/1000;*p++='0'+d/100%10;*p++='0'+d/10%10;*p++='.';*p++='0'+d%10;
    *p++=' ';*p++=e->lane?'A':'C';*p++=' ';
    p=append(p,e->dir==TRACE_TX?(e->n==8?"TX":"TX "):e->dir==TRACE_RX?"RX ":"DET ");
    p=append(p,trace_name[e->kind]);
    if(e->n){*p++=' ';for(unsigned i=0;i<e->n;i++)p=hexbyte(p,e->bytes[i]);}
    *p=0;tile_line(row,line,e->dir==TRACE_TX?T_TX:e->dir==TRACE_RX?T_RX:T_DET);
}
__attribute__((noinline)) static void ui_step(void){
    if(view==VIEW_PANEL)return;
    if(!ui_dirty&&view==VIEW_LOG&&ui_total!=call.trace_total){
        if(scroll&&call.trace_total>ui_total){
            unsigned max=call.trace_count>16?call.trace_count-16:0;
            scroll+=call.trace_total-ui_total;if(scroll>max)scroll=max;
        }
        ui_dirty=1;ui_row=0;
    }
    if(!ui_dirty)return;
    unsigned r=ui_row++;
    if(view==VIEW_MENU){
        if(r==0)tile_line(r,"PROTOCOL LOOP / FULL CALL",T_TEXT);
        else if(r==1)tile_line(r,"UP DOWN CHOOSE - A RUN",T_DET);
        else if(r<2+V32_MODES){
            unsigned i=r-2;
            char line[31],*p=line;
            *p++=i==menu_choice?'>':' ';*p++=' ';p=append(p,mode_name[i]);*p=0;
            tile_line(r,line,i==menu_choice?T_TX:T_TEXT);
        }else if(r==17)tile_line(r,"LOOPS DO NOT NEGOTIATE",T_DET);
        else if(r==18)tile_line(r,"B STOP   START BACK",T_TEXT);
        else if(r==19)tile_line(r,"SELECT TRACE",T_TEXT);
        else tile_line(r,"",T_TEXT);
    }else{
        if(r==0){
            if(scroll>call.trace_count)scroll=call.trace_count;
            ui_total=call.trace_total;unsigned end=ui_total-scroll;
            ui_visible=call.trace_count-scroll;if(ui_visible>16)ui_visible=16;
            ui_first=end-ui_visible;tile_line(0,"TRACE  C CALLER A ANSWER",T_TEXT);
        }else if(r==1)tile_line(r,"TX GREEN RX AMBER DET CYAN",T_TEXT);
        else if(r>=2&&r<18){
            if(r-2<ui_visible)log_line(r,ui_first+r-2);else tile_line(r,"",T_TEXT);
        }else if(r==18)tile_line(r,"RX V.21 R/E & QAM DTE",T_DET);
        else tile_line(r,"UP DOWN SCROLL SELECT PANEL",T_TEXT);
    }
    if(ui_row>=20){tile_front^=1;R16(0x04000008)=(3u<<2)|((30u+tile_front)<<8);R16(0x04000000)=0x0100;ui_dirty=0;ui_row=0;}
}
#define LPH 64
#define RPH 80
#define LCD 96
#define RCD 138
#define MODE_AUTO 180
#define MODE_HOLD 181
#define PAT_PRBS 182
#define PAT_ALT 183
#define PAT_FLAG 184
#define RX_CI 185
#define RX_CM 186
#define RX_JM 187
#define RX_CJ 188
#define RX_AC 189
#define RX_S 190
#define RX_FAIL 191
#define RX_RE 194
#define RX_QAM 195
__attribute__((section(".romtext"),noinline)) static void rect(unsigned x,unsigned y,unsigned w,unsigned h,unsigned c);
__attribute__((section(".romtext"),noinline)) static void digit(unsigned x,unsigned y,unsigned base){
    rect(x+1,y,4,1,base);rect(x+5,y+1,1,2,base+1);
    rect(x+5,y+4,1,2,base+2);rect(x+1,y+6,4,1,base+3);
    rect(x,y+4,1,2,base+4);rect(x,y+1,1,2,base+5);
    rect(x+1,y+3,4,1,base+6);
}
static void counter(unsigned base,unsigned n,unsigned color){
    static const uint8_t seg[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    if(n>999999)n=999999;
    for(unsigned j=6;j;){
        --j;unsigned d=n%10;n/=10;
        for(unsigned k=0;k<7;k++)PAL[base+j*7+k]=(seg[d]&(1u<<k))?color:PAL[0];
    }
}
#endif
__attribute__((section(".romtext"),noinline)) static void pixel(unsigned x,unsigned y,unsigned c){
    if(x>=240||y>=160)return;
    volatile uint16_t *p=VRAM+y*120+x/2;
    uint16_t old=*p;
    *p=(uint16_t)((x&1)?((old&255)|(c<<8)):((old&0xff00)|c));
}
__attribute__((section(".romtext"),noinline)) static void text(unsigned x,unsigned y,const char *s,unsigned c,unsigned scale){
    for(;*s;s++,x+=6*scale){
        unsigned i=(unsigned char)*s;
        if(i<32||i>90)continue;
        for(unsigned j=0;j<5;j++)for(unsigned k=0;k<7;k++)
            if(font5x7[i-32][j]&(1u<<k))
                for(unsigned dy=0;dy<scale;dy++)for(unsigned dx=0;dx<scale;dx++)
                    pixel(x+j*scale+dx,y+k*scale+dy,c);
    }
}
__attribute__((section(".romtext"),noinline)) static void rect(unsigned x,unsigned y,unsigned w,unsigned h,unsigned c){
    for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++)pixel(x+i,y+j,c);
}
__attribute__((section(".romtext"),noinline)) static void draw(void){
    R16(0x04000000)=0x0404;R16(0x04000020)=0x100;R16(0x04000026)=0x100;
    for(unsigned i=0;i<240*160/2;i++)VRAM[i]=0;
    PAL[0]=RGB(1,3,5);PAL[1]=GREEN;PAL[2]=INK;PAL[3]=AMBER;
#ifdef GBA_V32_LIVE
    text(8,1,"BAUD V.32BIS",1,2);
    text(153,2,"AUTO",MODE_AUTO,1);text(183,2,"HOLD",MODE_HOLD,1);text(210,2,"LOOP",MODE_LOOP,1);
    text(153,11,"PRBS",PAT_PRBS,1);text(183,11,"55",PAT_ALT,1);text(201,11,"FLAG",PAT_FLAG,1);
    text(8,18,"TX 14400 / 2400 BD",2,1);text(124,18,"RX",2,1);
    text(140,18,"CI",RX_CI,1);text(156,18,"CM",RX_CM,1);
    text(172,18,"JM",RX_JM,1);text(188,18,"CJ",RX_CJ,1);
    text(204,18,"AC",RX_AC,1);text(222,18,"S",RX_S,1);
    text(8,27,"CALLER L / TX",1,1);text(90,27,"RE",RX_RE,1);text(105,27,"QAM",RX_QAM,1);text(128,27,"ANSWER R / TX",3,1);
    static const char *const left[]={"IDLE","DIAL","CI","CM","CJ","A / C","S / S-BAR","TRN","R1 / R2 / E","B1","DATA 128 QAM"};
    static const char *const right[]={"IDLE","WAIT","ANSAM","JM","WAIT CJ","AC / CA","S / S-BAR","TRN","R / R3 / E","B1","DATA 128 QAM"};
    for(unsigned i=0;i<V32_PHASES;i++){
        unsigned y=36+i*8;
        rect(8,y,4,6,LPH+i);text(15,y,left[i],LPH+i,1);
        rect(128,y,4,6,RPH+i);text(135,y,right[i],RPH+i,1);
    }
    text(8,125,"SYM",2,1);text(128,125,"SYM",2,1);
    for(unsigned i=0;i<6;i++){digit(32+i*8,125,LCD+i*7);digit(152+i*8,125,RCD+i*7);}
    for(unsigned j=0;j<2;j++)for(unsigned i=0;i<12;i++){
        unsigned c=32+j*12+i;PAL[c]=DIM;rect(8+120*j+8*i,136,6,5,c);
    }
    text(8,148,"A RUN B STOP SEL LOG START MENU",2,1);text(210,148,"FAIL",RX_FAIL,1);
#else
    text(8,4,"BAUD MODEM",1,2);
    text(8,22,"NATIVE CALL REFERENCE PLAYER",3,1);
    static const char *const labels[]={"V.32BIS  14400 / 14400","V.34     33600 / 33600","V.90     31200 / 56000","V.92     48000 / 56000"};
    for(unsigned i=0;i<4;i++){
        PAL[16+i]=DIM;rect(9,37+12*i,5,7,16+i);text(20,37+12*i,labels[i],16+i,1);
    }
    text(8,89,"CALLER L",2,1);text(128,89,"ANSWER R",2,1);
    for(unsigned j=0;j<2;j++)for(unsigned i=0;i<12;i++){
        unsigned c=32+j*12+i;PAL[c]=DIM;rect(8+120*j+8*i,99,6,7,c);
    }
    static const char *const phases[]={"READY","DIAL","TRAIN","DATA","DISC","END"};
    for(unsigned i=0;i<6;i++){PAL[64+i]=DIM;text(8+39*i,115,phases[i],64+i,1);}
    text(8,128,"UP / DOWN SELECT   A PLAY",2,1);
    text(8,140,"B STOP  SELECT INFO LOG",2,1);
#endif
}
#ifdef GBA_V32_LIVE
static void number_update(void){
    if(number_step==1)counter(LCD,call.lane[0].train_count+call.lane[0].data_count,GREEN);
    else if(number_step==2)counter(RCD,call.lane[1].train_count+call.lane[1].data_count,AMBER);
    else for(unsigned i=0;i<12;i++){PAL[32+i]=i<meter_snap_l?GREEN:DIM;PAL[44+i]=i<meter_snap_r?AMBER:DIM;}
    if(++number_step>3)number_step=0;
}
static void publish_rx_results(void){
    unsigned sig=call.v8_result|(call.acq_result<<2)|(call.sync_result<<4)|(call.rate_result<<6)|
      (call.rate_rx[0].r_count<<8)|(call.rate_rx[1].r_count<<16)|
      (!!call.rate_rx[0].last_e<<24)|(!!call.rate_rx[1].last_e<<25);
    if(sig==published_state)return;
    published_state=sig;
    DBG[24]=call.v8_result;DBG[25]=call.acq_result;DBG[26]=call.sync_result;
    DBG[46]=call.rate_result;DBG[47]=call.rate_rx[0].r_count;DBG[48]=call.rate_rx[1].r_count;
    DBG[49]=call.rate_rx[0].last_e;DBG[50]=call.rate_rx[1].last_e;
}
#endif
#ifdef GBA_V32_LIVE
__attribute__((section(".romtext"),noinline)) static void phase_panel(void){
    unsigned lp=v32_live_phase(&call,0),rp=v32_live_phase(&call,1);
    for(unsigned i=0;i<V32_PHASES;i++){
        PAL[LPH+i]=i==lp?GREEN:DIM;
        PAL[RPH+i]=i==rp?AMBER:DIM;
    }
    DBG[19]=lp;DBG[20]=rp;
}
__attribute__((section(".romtext"),noinline))
#endif
static void panel(unsigned left,unsigned right){
#ifdef GBA_V32_LIVE
    number_step=1;meter_snap_l=left;meter_snap_r=right;
    PAL[MODE_AUTO]=mode==V32_AUTO?GREEN:DIM;PAL[MODE_HOLD]=mode==V32_HOLD?GREEN:DIM;PAL[MODE_LOOP]=mode>=V32_LOOP_CI?GREEN:DIM;
    PAL[PAT_PRBS]=mode&&pattern==V32_PRBS?GREEN:DIM;
    PAL[PAT_ALT]=mode&&pattern==V32_ALT?GREEN:DIM;
    PAL[PAT_FLAG]=mode&&pattern==V32_FLAGS?GREEN:DIM;
    unsigned ci=mode&&call.rx_low.ci,cm=mode&&call.rx_low.cm,jm=mode&&call.rx_high.jm,cj=mode&&call.rx_low.cj;
    PAL[RX_CI]=ci?GREEN:DIM;PAL[RX_CM]=cm?GREEN:DIM;
    PAL[RX_JM]=jm?AMBER:DIM;PAL[RX_CJ]=cj?GREEN:DIM;
    PAL[RX_AC]=mode&&(call.acq_result==1||(mode==V32_LOOP_AC&&call.ac[0].detected&&call.ac[1].detected))?GREEN:DIM;
    PAL[RX_S]=mode&&(call.sync_result==1||(mode>=V32_LOOP_S&&mode<=V32_LOOP_SBAR&&call.sync[0].detected&&call.sync[1].detected))?GREEN:DIM;
    PAL[RX_RE]=(call.rate_result==1||(mode==V32_LOOP_R&&call.rate_rx[0].r_count&&call.rate_rx[1].r_count))?GREEN:DIM;
    PAL[RX_QAM]=(mode==V32_HOLD||mode==V32_LOOP_DATA)&&call.qam_rx[0].state==QAM_DATA&&call.qam_rx[1].state==QAM_DATA?GREEN:DIM;
    PAL[RX_FAIL]=mode&&((call.stage==REF_END&&(call.v8_result==2||call.acq_result==2||call.sync_result==2||call.rate_result==2))||call.qam_rx[0].state==QAM_FAIL||call.qam_rx[1].state==QAM_FAIL||call.lab_reset_step)?RGB(31,4,4):PAL[0];
    DBG[21]=pattern;
    DBG[23]=(ci?1:0)|(cm?2:0)|(jm?4:0)|(cj?8:0)|
        (call.tone.detected?16:0)|(call.ac[0].detected?32:0)|(call.ac[1].detected?64:0)|
        (call.sync[0].detected?128:0)|(call.sync[1].detected?256:0);

#else
    for(unsigned i=0;i<4;i++)PAL[16+i]=i==mode?GREEN:INK;
    for(unsigned i=0;i<6;i++)PAL[64+i]=i==call.stage?AMBER:DIM;
#endif
#ifndef GBA_V32_LIVE
    for(unsigned i=0;i<12;i++){
        PAL[32+i]=i<left?GREEN:DIM;
        PAL[44+i]=i<right?AMBER:DIM;
    }
#endif
}
#ifdef GBA_V32_LIVE
__attribute__((section(".romtext"),noinline)) static void snapshot(void){
    DBG[24]=call.v8_result;DBG[25]=call.acq_result;DBG[26]=call.sync_result;
    DBG[27]=call.rx_low.bit_count;DBG[28]=call.rx_high.bit_count;
    DBG[29]=call.rx_low.bit_crc;DBG[30]=call.rx_high.bit_crc;
    DBG[31]=call.training_start[0];DBG[32]=call.training_start[1];
    DBG[33]=call.rx_low.cm;DBG[34]=call.rx_high.jm;
    DBG[35]=call.rx_low.byte_crc;DBG[36]=call.rx_high.byte_crc;
    DBG[46]=call.rate_result;DBG[47]=call.rate_rx[0].r_count;DBG[48]=call.rate_rx[1].r_count;DBG[49]=call.rate_rx[0].last_e;DBG[50]=call.rate_rx[1].last_e;
    DBG[53]=call.qam_rx[0].state;DBG[54]=call.qam_rx[1].state;DBG[55]=call.qam_rx[0].bytes;DBG[56]=call.qam_rx[1].bytes;DBG[57]=call.qam_rx[0].crc;DBG[58]=call.qam_rx[1].crc;DBG[59]=call.qam_rx[0].errors;DBG[60]=call.qam_rx[1].errors;DBG[61]=call.lab_retries;DBG[62]=call.lab_reset_step;
    DBG[37]=call.trace_total;DBG[38]=call.trace_crc;DBG[39]=call.trace_count;DBG[40]=call.trace_head;
    DBG[41]=(uint32_t)(uintptr_t)call.trace;DBG[42]=view;DBG[43]=menu_choice;DBG[44]=scroll;
    for(unsigned lane=0;lane<2;lane++){
        DBG[11+lane*4]=call.lane[lane].train_count;DBG[12+lane*4]=call.lane[lane].train_crc;
        DBG[13+lane*4]=call.lane[lane].data_count;DBG[14+lane*4]=call.lane[lane].data_crc;
    }
}
#endif
void gba_main(void){
    R16(0x04000208)=0;R16(0x04000102)=0;R16(0x04000106)=0;R16(0x0400010a)=0;
    for(unsigned i=0;i<=62;i++)DBG[i]=0;
    DBG[0]=0x434f4d50;
#ifdef GBA_V32_LIVE
    mode=1; /* Real-time HOLD is the normal interactive experience. */
#else
    mode=0;
#endif
    call.stage=REF_READY;draw();
#ifdef GBA_V32_LIVE
    init_tiles();menu_choice=mode;show_view(VIEW_PANEL);
#else
    info_tiles_init();
#endif
    panel(0,0);
#ifdef GBA_V32_LIVE
    phase_panel();snapshot();
#endif
    R16(0x04000084)=0x80;R16(0x04000088)=0x200;R16(0x04000082)=0x9a0c;
    for(unsigned i=0;i<4;i++){R32(0x040000a0)=0;R32(0x040000a4)=0;}
    R16(0x04000202)=TIMER1_BIT;R16(0x04000100)=(uint16_t)-2048;
    R16(0x04000104)=(uint16_t)-4;R16(0x04000106)=0xc4;R16(0x04000102)=0x80;
    R16(0x04000108)=0;R16(0x0400010a)=0x80;
    unsigned prev=0,lp=0,rp=0,blocks=0;
    for(;;){
        while(!(R16(0x04000202)&TIMER1_BIT)){}
        R16(0x04000202)=TIMER1_BIT;
        uint16_t began=R16(0x04000108);
        unsigned keys=(~R16(0x04000130))&0xff,press=keys&~prev;prev=keys;
#ifndef GBA_V32_LIVE
        if(press&0xc0){mode=(mode+((press&0x40)?3:1))&3;call.stage=REF_READY;call.info.mask=0;info_dirty=1;info_row=0;panel(0,0);}
        if(press&4)info_view_toggle();
#else
        if(press&8){if(view==VIEW_MENU)show_view(VIEW_PANEL);else{menu_choice=mode;show_view(VIEW_MENU);}}
        if(press&4){if(view==VIEW_LOG)show_view(VIEW_PANEL);else{scroll=0;show_view(VIEW_LOG);}}
        if(view==VIEW_MENU){
            if(press&0xc0){menu_choice=(menu_choice+((press&0x40)?V32_MODES-1:1))%V32_MODES;ui_dirty=1;ui_row=0;}
            if(press&1){mode=menu_choice;show_view(VIEW_PANEL);}
        }else if(view==VIEW_LOG){
            if(press&0xc0){
                if(press&0x40){if(scroll+16<call.trace_count)scroll++;}
                else if(scroll)scroll--;
                ui_dirty=1;ui_row=0;
            }
        }else if(mode&&(press&0xf0)){
            pattern=(pattern+((press&0x60)?2:1))%3;v32_live_set_pattern(&call,pattern);DBG[22]=call.t;
        }
#endif
        if(press&1){compare_start(&call,mode);DBG[6]=DBG[7]=DBG[8]=DBG[9]=0;lp=rp=blocks=0;
#ifdef GBA_V32_LIVE
            v32_live_set_pattern(&call,pattern);scroll=0;ui_dirty=1;ui_row=0;published_state=~0u;
#else
            info_dirty=1;info_row=0;
#endif
        }
        if(press&2){call.stage=REF_READY;panel(0,0);
#ifdef GBA_V32_LIVE
            if(view==VIEW_MENU)show_view(VIEW_PANEL);
            phase_panel();snapshot();
#endif
        }
#ifdef GBA_V32_LIVE
        unsigned held=(~R16(0x04000130))&0x300;
        call.mute=((held>>9)&1)|((held>>7)&2);
#else
        unsigned held=(~R16(0x04000130))&0x300;
        call.info.mute=((held>>9)&1)|((held>>7)&2);
#endif
        unsigned live=call.stage>=REF_DIAL&&call.stage<REF_END;
        uint32_t aw=0,bw=0;
        for(unsigned i=0;i<4;i++){
            int8_t a=0,b=0;compare_next(&call,&a,&b);
            aw|=(uint32_t)(uint8_t)a<<(8*i);bw|=(uint32_t)(uint8_t)b<<(8*i);
            unsigned ap=a<0?-(int)a:a,bp=b<0?-(int)b:b;
            if(ap>lp)lp=ap;if(bp>rp)rp=bp;
        }
        R32(0x040000a0)=aw;R32(0x040000a4)=bw;
        #ifdef GBA_V32_LIVE
        DBG[45]=1; /* debugger snapshot is being updated */
#endif
        DBG[1]=mode;DBG[2]=call.stage;DBG[3]=call.t;DBG[4]=call.crc;DBG[5]=call.source_crc;
        DBG[10]=call.source_count;
#ifdef GBA_V32_LIVE
        DBG[45]=0;
#endif
#ifdef GBA_V32_LIVE
        if(live&&call.stage==REF_END){
            for(unsigned lane=0;lane<2;lane++){
                DBG[11+lane*4]=call.lane[lane].train_count;DBG[12+lane*4]=call.lane[lane].train_crc;
                DBG[13+lane*4]=call.lane[lane].data_count;DBG[14+lane*4]=call.lane[lane].data_crc;
            }
        }
#endif
        unsigned panel_budget=5700;
#ifdef GBA_V32_LIVE
        panel_budget=5200;
#endif
#ifdef GBA_V32_LIVE
        unsigned ui_budget=5500;
#endif
#ifdef GBA_V32_LIVE
        if((mode==V32_HOLD&&!call.rate_result)||mode==V32_LOOP_R||mode==V32_LOOP_E){panel_budget=5000;ui_budget=5200;}
#endif
        unsigned work_flags=0;
#ifdef GBA_V32_LIVE
        /* The TX framing state already knows the short caller V.8 phases.
         * Publish changes even when the full panel cannot fit this block. */
        if(mode<=V32_HOLD&&call.stage==REF_TRAIN&&!call.lane[0].train_count){
            unsigned phase=call.tx_trace[0].phase,prev_phase=DBG[19];
            if(phase!=prev_phase){PAL[LPH+prev_phase]=DIM;PAL[LPH+phase]=GREEN;DBG[19]=phase;}
            if(call.tx_trace[1].phase==V32_MENU&&DBG[20]!=V32_MENU){PAL[RPH+DBG[20]]=DIM;PAL[RPH+V32_MENU]=AMBER;DBG[20]=V32_MENU;}
        }
        if((call.t&31u)==0&&(uint16_t)(R16(0x04000108)-began)<7450)publish_rx_results();
#endif
        if(live&&call.stage==REF_END)blocks=64;
        ++blocks;
#ifdef GBA_V32_LIVE
        if(live&&((call.t&127u)==0||call.stage==REF_END))phase_pending=1;
        if(live&&((call.t&255u)==0||call.stage==REF_END))snapshot_pending=1;
        if(phase_pending&&(uint16_t)(R16(0x04000108)-began)<6100){phase_panel();phase_pending=0;work_flags=5;}
        else
#endif
        if(blocks>=64&&(uint16_t)(R16(0x04000108)-began)<panel_budget){
            panel((lp*12+127)>>7,(rp*12+127)>>7);blocks=lp=rp=0;work_flags=1;
#ifdef GBA_V32_LIVE
            snapshot_pending=1;
#endif
        }
#ifdef GBA_V32_LIVE
        else if(snapshot_pending&&(uint16_t)(R16(0x04000108)-began)<6100){snapshot();snapshot_pending=0;work_flags=4;}
        else if(view==VIEW_PANEL&&number_step&&(uint16_t)(R16(0x04000108)-began)<6100){number_update();work_flags=3;}
        else if((uint16_t)(R16(0x04000108)-began)<ui_budget){ui_step();work_flags=2;}
#else
        else if(DBG[11]!=call.info.mask&&(uint16_t)(R16(0x04000108)-began)<4700){info_publish();work_flags=4;}
        else if((uint16_t)(R16(0x04000108)-began)<5650){info_ui_step();work_flags=2;}
#endif
        unsigned elapsed=(uint16_t)(R16(0x04000108)-began);
        if(live){DBG[6]+=elapsed;DBG[7]++;if(elapsed>DBG[8])DBG[8]=elapsed;}
        if(R16(0x04000202)&TIMER1_BIT){DBG[9]++;DBG[51]=call.t;DBG[52]=work_flags;}
    }
}
