#include "up_payload_expect.h"
/* Exercise the released cartridge itself, including key-driven full calls. */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <mgba/flags.h>
#include <mgba/core/core.h>
#include <mgba/core/blip_buf.h>
#include "modem_tones.h"
#include "dil_profiles.h"
#include "font5x7.h"
#define BASE 0x02000000u
static unsigned rd(struct mCore*c,unsigned n){return c->busRead32(c,BASE+4*n);}
static void frames(struct mCore*c,unsigned n){
    while(n--){c->runFrame(c);short v[4096];blip_read_samples(c->getAudioChannel(c,0),v,4096,0);blip_read_samples(c->getAudioChannel(c,1),v,4096,0);}
}
static void key(struct mCore*c,unsigned k){c->setKeys(c,k);frames(c,1);c->setKeys(c,0);frames(c,1);}
static void panel(const color_t *video,const char *path){
    FILE*f=fopen(path,"wb");assert(f);fprintf(f,"P6\n240 160\n255\n");
    for(unsigned i=0;i<240*160;i++){fputc(video[i]&255,f);fputc((video[i]>>8)&255,f);fputc((video[i]>>16)&255,f);}fclose(f);
}
static int glyph(struct mCore*c,unsigned row,const char *label,unsigned ink){
    for(unsigned j=0;label[j];j++)for(unsigned y=0;y<7;y++)for(unsigned x=0;x<6;x+=2){
        unsigned ch=label[j]-32;
        unsigned a=x<5&&(font5x7[ch][x]&(1u<<y))?ink:0;
        unsigned b=x+1<5&&(font5x7[ch][x+1]&(1u<<y))?ink:0;
        if(c->busRead16(c,0x0600a000+2*((row*8+y)*120+j*3+x/2))!=(a|(b<<8)))return 0;
    }
    return 1;
}
int main(int argc,char **argv){
    if(argc!=2)return 2;
    struct mCore*c=mCoreFind(argv[1]);assert(c&&c->init(c));mCoreInitConfig(c,"baud-ui-test");
    c->opts.useBios=false;c->opts.skipBios=true;c->opts.sampleRate=32768;
    color_t *video=calloc(240*160,sizeof(*video));assert(video);c->setVideoBuffer(c,video,240);
    assert(mCoreLoadFile(c,argv[1]));c->setAudioBufferSize(c,4096);c->reset(c);
    frames(c,12);panel(video,"/tmp/baud-intro.ppm");frames(c,68);assert(rd(c,0)==0x42415544);
    assert(c->busRead16(c,0x05000140)!=c->busRead16(c,0x0500015e));panel(video,"/tmp/baud-panel.ppm");
    assert(rd(c,150)==0);
    key(c,2);key(c,8);frames(c,70);assert(rd(c,105)==2);assert(glyph(c,0,"BAUD MODEM / LAB MENU",1));panel(video,"/tmp/baud-menu.ppm");
    /* Fifth menu row and all three reversible settings. */
    key(c,64);assert(rd(c,109)==4);
    frames(c,90);assert(glyph(c,17,"AUTO / LOAD BASED",5));
    key(c,1);assert(rd(c,150)==1&&!rd(c,151));
    key(c,16);assert(rd(c,150)==2&&rd(c,151));
    key(c,16);assert(rd(c,150)==0&&!rd(c,151));
    key(c,128);assert(rd(c,109)==0);
    for(unsigned run=0;run<7;run++){
        unsigned profile=run<5?run:4,mode=run<5?0:run-4;
        if(run<5)key(c,16);
        else {key(c,64);assert(rd(c,109)==4);key(c,16);assert(rd(c,150)==mode);key(c,128);}
        assert(rd(c,107)==profile);key(c,1);assert(rd(c,106)==profile);
        /* Keep the log visible during the call, then check actual payload. */
        key(c,4);assert(rd(c,105)==1);frames(c,80);
        assert(glyph(c,0,"BAUD MODEM / LIVE TX AND RX LOG",1));
        unsigned miss=rd(c,4),priority_frames=0,data_frames=0;
        for(unsigned i=0;i<2000&&rd(c,3)!=DONE;i++){
            frames(c,1);
            if(rd(c,3)==UP_DATA){data_frames++;if(rd(c,151))priority_frames++;}
            if(rd(c,4)!=miss){printf("miss stage %u +%u\n",rd(c,3),rd(c,4)-miss);miss=rd(c,4);}
        }
        assert(data_frames>80);
        assert(mode==1?priority_frames==0:priority_frames>80);
        printf("refresh mode %u: %u/%u data frames DSP priority\n",mode,priority_frames,data_frames);
        frames(c,10);
        printf("profile %u: Ja %u, DIL %u good/%u bad, payload %u bytes, hash %08x, misses %u, peak %u\n",profile,rd(c,102),rd(c,69),rd(c,70),rd(c,97),rd(c,99),rd(c,4),rd(c,15));fflush(stdout);
        assert(rd(c,102)==(profile==3?1:3)&&rd(c,70)==0&&rd(c,69)==((unsigned[]){500,144,119,197,120})[profile]);
        if(profile==3)assert(rd(c,59)==30000&&rd(c,61)==13&&rd(c,53)>14000);
        assert(rd(c,11)==((unsigned[]){0xdac88ec5,0xde847f7d,0x987e8ccd,0x7afa4c07,0x703415bd})[profile]);
        /* FIFO-polled audio has four-sample deadlines; the DMA ROM
           actually has a 16-sample batch deadline. A UI glyph can push
           one constituent block above 8192 without losing audio. */
        unsigned dma=c->busRead32(c,BASE+0x400)==0x444d4131u;
        unsigned peak=dma?c->busRead32(c,BASE+0x40c):rd(c,15);
        printf("  actual %s peak %u / %u cycles\n",dma?"DMA":"poll",peak,dma?32768:8192);
        if(dma)printf("  DMA CPU average %.2f%%\n",100.0*c->busRead32(c,BASE+0x408)/(32768.0*c->busRead32(c,BASE+0x404)));
        assert(rd(c,90)==3&&rd(c,97)==12800&&rd(c,99)==0x42452ac5&&rd(c,4)==0&&peak<(dma?32768:8192));
        frames(c,70);assert(rd(c,115)==7&&!rd(c,116)&&rd(c,120)==7&&rd(c,121)==3&&rd(c,122)>1147);assert(rd(c,124)==26&&!rd(c,125)&&rd(c,126)==6387&&!rd(c,127)&&rd(c,128)==UP_IQ_HASH&&!rd(c,130)&&!rd(c,132));assert(rd(c,133)==798&&rd(c,134)==7780&&!rd(c,135)&&!rd(c,136)&&rd(c,137)==UP_RAW_FLAGS&&rd(c,138)==UP_RAW_HASH);assert(rd(c,145)==800&&!rd(c,146)&&!rd(c,149));if(dma)assert(rd(c,131)<160&&rd(c,148)<(mode==1?512:128));printf("  RX PCM peak %u samples, decision peak %u\n",rd(c,131),rd(c,148));assert(rd(c,140)==UP_PAYLOAD_FRAMES&&rd(c,141)==UP_PAYLOAD_BYTES&&!rd(c,142)&&rd(c,143)==UP_PAYLOAD_HASH&&rd(c,144)==UP_PAYLOAD_FRAMES);assert(rd(c,112)==50&&rd(c,114)==50);printf("  All %u TX / %u RX payload frames logged (%u events)\n",rd(c,114),rd(c,112),rd(c,113));panel(video,"/tmp/baud-log.ppm");key(c,8);frames(c,5);assert(rd(c,105)==2);
    }
    /* Front-panel shortcut also wraps and restores AUTO. */
    key(c,8);assert(rd(c,105)==0);key(c,16);assert(rd(c,150)==0);
    key(c,32);assert(rd(c,150)==2);key(c,16);assert(rd(c,150)==0);
    key(c,8);assert(rd(c,105)==2);
    key(c,128);key(c,128);assert(rd(c,109)==2&&rd(c,108)==DIL);key(c,1);frames(c,180);
    printf("loop signal %u repeats %u misses %u\n",rd(c,110),rd(c,111),rd(c,4));assert(rd(c,110)==DIL&&rd(c,111)>1&&rd(c,4)==0);
    key(c,2);assert(rd(c,3)==DONE);c->deinit(c);free(video);
}
