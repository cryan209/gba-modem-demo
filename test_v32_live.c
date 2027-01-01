#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
#include <math.h>
#include <mgba/flags.h>
#include <mgba/core/core.h>
#include <mgba/core/blip_buf.h>
#include "v32_live.h"
#include "v32_fixture.h"
#define BASE 0x02000000u
static unsigned rd(struct mCore *c,unsigned i){return c->busRead32(c,BASE+4*i);}
static void key(struct mCore *c,unsigned k){c->setKeys(c,k);c->runFrame(c);c->setKeys(c,0);c->runFrame(c);}
static void wav16(FILE *f,unsigned x){fputc(x&255,f);fputc((x>>8)&255,f);}
static void wav32(FILE *f,unsigned x){wav16(f,x);wav16(f,x>>16);}
static void header(FILE *f,unsigned n){
    fwrite("RIFF",1,4,f);wav32(f,n*4+36);fwrite("WAVEfmt ",1,8,f);wav32(f,16);
    wav16(f,1);wav16(f,2);wav32(f,32768);wav32(f,131072);wav16(f,4);wav16(f,16);
    fwrite("data",1,4,f);wav32(f,n*4);
}
static void screenshot(const color_t *v){
    FILE *f=fopen("build/v32-live/data.ppm","wb");assert(f);fprintf(f,"P6\n240 160\n255\n");
    for(int i=0;i<240*160;i++){fputc(v[i]&255,f);fputc((v[i]>>8)&255,f);fputc((v[i]>>16)&255,f);}fclose(f);
}
static void advance(v32_live_t *s,unsigned until){
    assert(until>=s->t);
    while(s->t<until){int8_t a,b;v32_live_next(s,&a,&b);assert(s->stage!=REF_END);}
}
static void compare_hold(struct mCore *c,v32_live_t *s){
    advance(s,rd(c,3));assert(s->crc==rd(c,4)&&s->source_crc==rd(c,5));
}
int main(int argc,char **argv){
    assert(argc==2);v32_lane_t s;v32_lane_start(&s,0);int re,im;
    for(unsigned i=0;i<V32_CALLER_STARTUP;i++)v32_lane_symbol(&s,&re,&im);
    assert(s.train_crc==V32_CALLER_TRAIN_CRC);
    FILE *native=fopen("reference/v32-live/caller-native-symbols.txt","r");assert(native);
    for(unsigned i=0;i<V32_DATA_SYMBOLS;i++){
        unsigned v;assert(fscanf(native,"%u",&v)==1);assert(v32_lane_symbol(&s,&re,&im)==v);
    }
    fclose(native);assert(s.data_crc==V32_CALLER_DATA_CRC);
    printf("Independent native caller symbol dump: %u/%u exact, first 128 B1 included.\n",V32_DATA_SYMBOLS,V32_DATA_SYMBOLS);
    v32_live_t host;v32_live_start(&host,0);unsigned count=0;
    FILE *raw=fopen("build/v32-live/host-speaker.raw","wb");assert(raw);
    while(host.stage!=REF_END){int8_t a,b;v32_live_next(&host,&a,&b);if(host.stage!=REF_END){fputc((uint8_t)a,raw);fputc((uint8_t)b,raw);count++;}}
    fclose(raw);
    assert(host.lane[0].train_count==V32_CALLER_STARTUP&&host.lane[0].train_crc==V32_CALLER_TRAIN_CRC);
    assert(host.lane[1].train_count==V32_ANSWER_STARTUP&&host.lane[1].train_crc==V32_ANSWER_TRAIN_CRC);
    assert(host.lane[0].data_count==V32_DATA_SYMBOLS&&host.lane[0].data_crc==V32_CALLER_DATA_CRC);
    assert(host.lane[1].data_count==V32_DATA_SYMBOLS&&host.lane[1].data_crc==V32_ANSWER_DATA_CRC);
    struct mCore *c=mCoreFind(argv[1]);assert(c&&c->init(c));mCoreInitConfig(c,"baud-v32");
    c->opts.useBios=false;c->opts.skipBios=true;c->opts.sampleRate=32768;
    color_t *video=calloc(240*160,sizeof(color_t));assert(video);c->setVideoBuffer(c,video,240);
    assert(mCoreLoadFile(c,argv[1]));c->setAudioBufferSize(c,4096);c->reset(c);
    blip_t *l=c->getAudioChannel(c,0),*r=c->getAudioChannel(c,1);
    blip_set_rates(l,c->frequency(c),32768);blip_set_rates(r,c->frequency(c),32768);
    for(unsigned i=0;i<30;i++)c->runFrame(c);assert(rd(c,0)==0x434f4d50&&rd(c,2)==REF_READY&&rd(c,1)==1);
    key(c,4);assert(rd(c,1)==0); /* select finite reference regression */
    blip_clear(l);blip_clear(r);c->setKeys(c,1);c->runFrame(c);c->setKeys(c,0);
    FILE *f=fopen("build/v32-live/actual-speaker.wav","wb");assert(f);header(f,0);
    unsigned frames=0,seen=0,shot=0,data_frames=0,phases[2]={0,0};double power[2]={0,0};
    for(unsigned i=0;i<2000;i++){
        unsigned st=rd(c,2);seen|=1u<<st;
        for(unsigned lane=0;lane<2;lane++){unsigned phase=rd(c,19+lane);assert(phase<V32_PHASES);phases[lane]|=1u<<phase;}
        short x[4096],y[4096];int n=blip_read_samples(l,x,4096,0),m=blip_read_samples(r,y,4096,0);assert(n==m);
        for(int j=0;j<n;j++){wav16(f,x[j]);wav16(f,y[j]);if(st==REF_DATA){power[0]+=(double)x[j]*x[j];power[1]+=(double)y[j]*y[j];data_frames++;}}
        frames+=n;if(st==REF_DATA&&!shot&&data_frames>10000){screenshot(video);shot=1;}
        if(st==REF_END)break;c->runFrame(c);
    }
    fseek(f,0,SEEK_SET);header(f,frames);fclose(f);
    printf("ARM sample CRC %08x / %08x, %u/%u frames; source %08x/%08x (%u frames), stages %x\n",rd(c,4),host.crc,rd(c,3),count,rd(c,5),host.source_crc,rd(c,10),seen);
    assert(rd(c,2)==REF_END&&rd(c,3)==count&&rd(c,4)==host.crc&&rd(c,5)==host.source_crc&&rd(c,10)==host.source_count&&(seen&0x3e)==0x3e);
    for(unsigned i=0;i<2;i++){
        printf("Lane %u: training %u %08x; data %u %08x\n",i,rd(c,11+4*i),rd(c,12+4*i),rd(c,13+4*i),rd(c,14+4*i));
        assert(rd(c,11+4*i)==host.lane[i].train_count&&rd(c,12+4*i)==host.lane[i].train_crc&&rd(c,13+4*i)==host.lane[i].data_count&&rd(c,14+4*i)==host.lane[i].data_crc);
    }
    assert((phases[0]&0x7ff)==0x7ff);assert((phases[1]&0x7ff)==(0x7ff&~((1<<V32_DIAL)|(1<<V32_CJ))));
    printf("Live phase masks caller %x answer %x\n",phases[0],phases[1]);
    printf("CPU %.2f%% avg, %.2f%% peak, deadlines %u; data RMS %.0f / %.0f\n",100.0*rd(c,6)/rd(c,7)/8192,100.0*rd(c,8)/8192,rd(c,9),sqrt(power[0]/data_frames),sqrt(power[1]/data_frames));
    assert(rd(c,9)==0&&rd(c,8)<8192&&power[0]>10000&&power[1]>10000);
    key(c,1);assert(rd(c,2)==REF_DIAL&&rd(c,3)<1000);key(c,2);assert(rd(c,2)==REF_READY);
    key(c,1);for(unsigned i=0;i<2000&&rd(c,2)!=REF_END;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,2)==REF_END&&rd(c,3)==count&&rd(c,4)==host.crc&&rd(c,9)==0);
    /* An actual sustained transmitter: no finite data fixture, selectable
     * DTE bit source, scrambler/filter/trellis run continuously. */
    key(c,4);assert(rd(c,1)==1);
    key(c,1);
    for(unsigned i=0;i<3600;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,2)==REF_DATA&&rd(c,13)>V32_DATA_SYMBOLS&&rd(c,17)>V32_DATA_SYMBOLS);
    assert(rd(c,19)==V32_DATA&&rd(c,20)==V32_DATA&&rd(c,9)==0);
    v32_live_t hold;v32_live_start(&hold,1);compare_hold(c,&hold);
    unsigned before=rd(c,13),crc=rd(c,14);
    key(c,0x10);for(unsigned i=0;i<120;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,21)==V32_ALT&&rd(c,13)>before&&rd(c,14)!=crc);
    advance(&hold,rd(c,22));v32_live_set_pattern(&hold,V32_ALT);compare_hold(c,&hold);
    key(c,0x10);for(unsigned i=0;i<120;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,21)==V32_FLAGS&&rd(c,2)==REF_DATA&&rd(c,9)==0);
    advance(&hold,rd(c,22));v32_live_set_pattern(&hold,V32_FLAGS);compare_hold(c,&hold);
    printf("HOLD: %u / %u transmitted data symbols, pattern %u, %u deadline misses, worst %.2f%%; live pattern-change sample CRCs exact\n",rd(c,13),rd(c,17),rd(c,21),rd(c,9),100.0*rd(c,8)/8192);
    assert(rd(c,8)<8192);screenshot(video);key(c,2);assert(rd(c,2)==REF_READY);
    key(c,4);assert(rd(c,1)==0);
    /* Separate source-pattern checks through independent lane initialization. */
    uint32_t crc_by_pat[3];
    for(unsigned pattern=0;pattern<3;pattern++){
        v32_lane_start(&s,0);s.stream=1;s.pattern=pattern;
        for(unsigned i=0;i<V32_CALLER_STARTUP+2048;i++)v32_lane_symbol(&s,&re,&im);
        crc_by_pat[pattern]=s.data_crc;assert(s.data_count==2048);
    }
    assert(crc_by_pat[0]!=crc_by_pat[1]&&crc_by_pat[1]!=crc_by_pat[2]&&crc_by_pat[0]!=crc_by_pat[2]);
    c->deinit(c);free(video);puts("Full repeat, phase panel, HOLD mode and bit sources verified on ARM7.");return 0;
}
