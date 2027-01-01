/* Reference comparison player, not an interoperable modem. */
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
static void pixel(unsigned x,unsigned y,unsigned c){
    if(x>=240||y>=160)return;
    volatile uint16_t *p=VRAM+y*120+x/2;
    uint16_t old=*p;
    *p=(uint16_t)((x&1)?((old&255)|(c<<8)):((old&0xff00)|c));
}
static void text(unsigned x,unsigned y,const char *s,unsigned c,unsigned scale){
    for(;*s;s++,x+=6*scale){
        unsigned i=(unsigned char)*s;
        if(i<32||i>90)continue;
        for(unsigned j=0;j<5;j++)for(unsigned k=0;k<7;k++)
            if(font5x7[i-32][j]&(1u<<k))
                for(unsigned dy=0;dy<scale;dy++)for(unsigned dx=0;dx<scale;dx++)
                    pixel(x+j*scale+dx,y+k*scale+dy,c);
    }
}
static void rect(unsigned x,unsigned y,unsigned w,unsigned h,unsigned c){
    for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++)pixel(x+i,y+j,c);
}
static void draw(void){
    R16(0x04000000)=0x0404;R16(0x04000020)=0x100;R16(0x04000026)=0x100;
    for(unsigned i=0;i<240*160/2;i++)VRAM[i]=0;
    PAL[0]=RGB(1,3,5);PAL[1]=GREEN;PAL[2]=INK;PAL[3]=AMBER;
    text(8,4,"BAUD MODEM",1,2);
#ifdef GBA_V32_LIVE
    text(8,22,"V.32BIS LIVE TRANSMITTER",3,1);
    text(8,38,"14400 / 14400 - 2400 BAUD",1,1);
    text(8,51,"S / S-BAR / TRN / R / E",2,1);
    text(8,64,"B1 / 128 QAM TRELLIS DATA",2,1);
    text(8,76,"SCRIPTED STARTUP - NO RX",3,1);
#else
    text(8,22,"NATIVE CALL REFERENCE PLAYER",3,1);
    static const char *const labels[]={"V.32BIS  14400 / 14400","V.34     33600 / 33600","V.90     31200 / 56000","V.92     48000 / 56000"};
    for(unsigned i=0;i<4;i++){
        PAL[16+i]=DIM;rect(9,37+12*i,5,7,16+i);text(20,37+12*i,labels[i],16+i,1);
    }
#endif
    text(8,89,"CALLER L",2,1);text(128,89,"ANSWER R",2,1);
    for(unsigned j=0;j<2;j++)for(unsigned i=0;i<12;i++){
        unsigned c=32+j*12+i;PAL[c]=DIM;rect(8+120*j+8*i,99,6,7,c);
    }
#ifdef GBA_V32_LIVE
    static const char *const phases[]={"READY","DIAL","TRAIN","DATA","TAIL","END"};
#else
    static const char *const phases[]={"READY","DIAL","TRAIN","DATA","DISC","END"};
#endif
    for(unsigned i=0;i<6;i++){PAL[64+i]=DIM;text(8+39*i,115,phases[i],64+i,1);}
#ifdef GBA_V32_LIVE
    text(8,128,"A START / RESTART",2,1);
#else
    text(8,128,"UP / DOWN SELECT   A PLAY",2,1);
#endif
    text(8,140,"B STOP   NO LIVE LINE",2,1);
}
static void panel(unsigned left,unsigned right){
#ifndef GBA_V32_LIVE
    for(unsigned i=0;i<4;i++)PAL[16+i]=i==mode?GREEN:INK;
#endif
    for(unsigned i=0;i<6;i++)PAL[64+i]=i==call.stage?AMBER:DIM;
    for(unsigned i=0;i<12;i++){
        PAL[32+i]=i<left?GREEN:DIM;
        PAL[44+i]=i<right?AMBER:DIM;
    }
}
void gba_main(void){
    R16(0x04000208)=0;R16(0x04000102)=0;R16(0x04000106)=0;R16(0x0400010a)=0;
    for(unsigned i=0;i<=18;i++)DBG[i]=0;
    DBG[0]=0x434f4d50;mode=0;call.stage=REF_READY;draw();panel(0,0);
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
        unsigned keys=(~R16(0x04000130))&0xc3,press=keys&~prev;prev=keys;
#ifndef GBA_V32_LIVE
        if(press&0xc0){mode=(mode+((press&0x40)?3:1))&3;call.stage=REF_READY;panel(0,0);}
#endif
        if(press&1){compare_start(&call,mode);DBG[6]=DBG[7]=DBG[8]=DBG[9]=0;lp=rp=blocks=0;}
        if(press&2){call.stage=REF_READY;panel(0,0);}
        unsigned live=call.stage>=REF_DIAL&&call.stage<REF_END;
        uint32_t aw=0,bw=0;
        for(unsigned i=0;i<4;i++){
            int8_t a=0,b=0;compare_next(&call,&a,&b);
            aw|=(uint32_t)(uint8_t)a<<(8*i);bw|=(uint32_t)(uint8_t)b<<(8*i);
            unsigned ap=a<0?-(int)a:a,bp=b<0?-(int)b:b;
            if(ap>lp)lp=ap;if(bp>rp)rp=bp;
        }
        R32(0x040000a0)=aw;R32(0x040000a4)=bw;
        DBG[1]=mode;DBG[2]=call.stage;DBG[3]=call.t;DBG[4]=call.crc;DBG[5]=call.source_crc;
        DBG[10]=call.source_count;
#ifdef GBA_V32_LIVE
        if(live&&call.stage==REF_END){
            for(unsigned lane=0;lane<2;lane++){
                DBG[11+lane*4]=call.lane[lane].train_count;DBG[12+lane*4]=call.lane[lane].train_crc;
                DBG[13+lane*4]=call.lane[lane].data_count;DBG[14+lane*4]=call.lane[lane].data_crc;
            }
        }
#endif
        if(++blocks==64||(live&&call.stage==REF_END)){
            panel((lp*12+127)>>7,(rp*12+127)>>7);blocks=lp=rp=0;
        }
        unsigned elapsed=(uint16_t)(R16(0x04000108)-began);
        if(live){DBG[6]+=elapsed;DBG[7]++;if(elapsed>DBG[8])DBG[8]=elapsed;}
        if(R16(0x04000202)&TIMER1_BIT)DBG[9]++;
    }
}
