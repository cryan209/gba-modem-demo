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
static void screenshot_at(const color_t *v,const char *path){
    FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n240 160\n255\n");
    for(int i=0;i<240*160;i++){fputc(v[i]&255,f);fputc((v[i]>>8)&255,f);fputc((v[i]>>16)&255,f);}fclose(f);
}
static void screenshot(const color_t *v){screenshot_at(v,"build/v32-live/data.ppm");}
static void menu_pick(struct mCore *c,unsigned wanted){
    unsigned at=rd(c,1);key(c,8);assert(rd(c,42)==2);
    while(at!=wanted){key(c,0x80);at=(at+1)%V32_MODES;}
    assert(rd(c,43)==wanted);
}
static int tile_contains(struct mCore *c,unsigned row,const char *s){
    for(unsigned x=0;x<30;x++){
        unsigned n=0;
        unsigned map=0x06000000+((c->busRead16(c,0x04000008)>>8&31)<<11);
        while(s[n]&&x+n<30&&(c->busRead16(c,map+2*(row*32+x+n))&0x3ff)==(unsigned)(s[n]-32))n++;
        if(!s[n])return 1;
    }
    return 0;
}
static void check_trace(struct mCore *c,const v32_live_t *h){
    assert(rd(c,37)==h->trace_total&&rd(c,38)==h->trace_crc&&rd(c,39)==h->trace_count);
    unsigned pos=rd(c,40),base=rd(c,41),rx=0,rate=0,txdata=0,rxdata=0;
    assert(base>=0x02001000&&base+4096<0x02040000);
    for(unsigned i=0;i<h->trace_count;i++){
        const v32_trace_event_t *e=v32_trace_get(h,i);
        unsigned addr=base+16*((pos-h->trace_count+i)&255);
        assert(c->busRead32(c,addr)==e->stamp);
        assert(c->busRead32(c,addr+4)==(e->lane|(e->dir<<8)|(e->kind<<16)|(e->n<<24)));
        for(unsigned j=0;j<8;j++)assert(c->busRead8(c,addr+8+j)==e->bytes[j]);
        if(e->dir==TRACE_RX){if(e->kind<=TRACE_CJ)rx++;else if(e->kind==TRACE_DTE){assert(e->n==6);rxdata++;}else{assert(e->kind==TRACE_R||e->kind==TRACE_E);rate++;}}
        if(e->kind>=TRACE_DTE&&e->kind<=TRACE_QAM&&e->dir==TRACE_TX)txdata++;
        if(e->kind==TRACE_TSYM){assert(e->dir==TRACE_TX&&e->n==8);for(unsigned j=0;j<8;j++)assert(e->bytes[j]<4||e->bytes[j]==255);}
        if(e->kind==TRACE_R){assert((e->dir==TRACE_TX||e->dir==TRACE_RX)&&e->n==2&&((e->bytes[0]==0xf0&&e->bytes[1]==0x9f)||(e->bytes[0]==0x90&&e->bytes[1]==0x99)));}
        if(e->kind==TRACE_E){assert((e->dir==TRACE_TX||e->dir==TRACE_RX)&&e->n==2&&e->bytes[0]==0x9f&&e->bytes[1]==0x99);}
        if(e->kind==TRACE_B1){assert(e->dir==TRACE_TX&&e->n==6);for(unsigned j=0;j<6;j++)assert(e->bytes[j]==255);}
    }
    printf("Actual ARM trace ring: %u events, %u recovered V.21 frames, %u recovered R/E words, %u TX data snapshots, %u RX data snapshots; byte-exact host match.\n",h->trace_count,rx,rate,txdata,rxdata);
}
static void assert_latest_dte(const v32_live_t *s,unsigned expected){
    for(unsigned i=s->trace_count;i;i--){
        const v32_trace_event_t *e=v32_trace_get(s,i-1);
        if(e->lane==0&&e->kind==TRACE_DTE&&e->dir==TRACE_TX){
            assert(e->n==6);for(unsigned j=0;j<6;j++)assert(e->bytes[j]==expected);return;
        }
    }
    assert(0);
}
static uint32_t expected_crc(unsigned n,unsigned flags){
    uint32_t crc=2166136261u,prbs=0x7fff;
    for(unsigned j=0;j<n;j++){
        unsigned byte=0;
        if(flags)byte=0x7e;
        else for(unsigned k=0;k<8;k++){
            byte|=((prbs>>14)&1)<<k;
            prbs=((prbs<<1)|(((prbs>>14)^(prbs>>13))&1))&0x7fff;
        }
        crc=(crc^byte)*16777619u;
    }
    return crc;
}
static uint32_t expected_mixed_crc(unsigned n,unsigned alt_start,unsigned flags_start){
    uint32_t crc=2166136261u,prbs=0x7fff;unsigned bit=0;
    for(unsigned j=0;j<n;j++){
        unsigned byte=0;
        for(unsigned k=0;k<8;k++,bit++){
            unsigned b;
            if(bit<alt_start){b=(prbs>>14)&1;prbs=((prbs<<1)|(((prbs>>14)^(prbs>>13))&1))&0x7fff;}
            else if(bit<flags_start)b=(bit&1)^1;
            else b=(0x7e>>(bit&7))&1;
            byte|=b<<k;
        }
        crc=(crc^byte)*16777619u;
    }
    return crc;
}
static void assert_latest_rx(const v32_live_t *s,unsigned expected){
    for(unsigned i=s->trace_count;i;i--){
        const v32_trace_event_t *e=v32_trace_get(s,i-1);
        if(e->lane==1&&e->kind==TRACE_DTE&&e->dir==TRACE_RX){
            assert(e->n==6);for(unsigned j=0;j<6;j++)assert(e->bytes[j]==expected);return;
        }
    }
    assert(0);
}
static void advance(v32_live_t *s,unsigned until){
    assert(until>=s->t);
    while(s->t<until){int8_t a,b;v32_live_next(s,&a,&b);assert(s->stage!=REF_END);}
}
static void compare_hold(struct mCore *c,v32_live_t *s){
    while(rd(c,45)){c->runFrame(c);blip_clear(c->getAudioChannel(c,0));blip_clear(c->getAudioChannel(c,1));}
    advance(s,rd(c,3));
    if(s->crc!=rd(c,4)||s->source_crc!=rd(c,5))fprintf(stderr,"HOLD mismatch t%u crc %08x/%08x source %08x/%08x mode %u pattern %u/%u stage %u/%u\n",s->t,s->crc,rd(c,4),s->source_crc,rd(c,5),rd(c,1),s->lane[0].pattern,rd(c,21),s->stage,rd(c,2));
    assert(s->crc==rd(c,4)&&s->source_crc==rd(c,5));
}
/* Independent floating-point waveforms, not the modem's DDS, give
 * positive and cross-mode negative controls for all three detectors. */
static void check_acq(void){
    unsigned cases=0;const double pi=3.141592653589793;
    for(unsigned kind=0;kind<3;kind++)for(unsigned wave=0;wave<5;wave++)
        for(unsigned amp=18;amp<=42;amp+=12)for(unsigned phase=0;phase<8;phase++){
            v32_acq_rx_t d;v32_acq_init(&d,kind);
            double shift=2*pi*phase/8;
            for(unsigned n=0;n<640;n++){
                double t=2*pi*n/8000, a=0;
                if(wave==0)a=amp*sin(1800*t+shift);
                if(wave==1||wave==2)a=amp*(sin(600*t+shift)+sin(3000*t-shift));
                if(wave==2)a+=1.41421356237*amp*sin(1800*t+shift*.5);
                if(wave==3)a=amp*sin(2100*t+shift);
                if(a>127)a=127;if(a< -127)a=-127;
                v32_acq_push(&d,(int8_t)lrint(a));
            }
            assert(d.detected==(kind==wave));cases++;
        }
    printf("Independent acquisition waveforms: %u A/C, AC and S positive/negative cases PASS\n",cases);
}
static void wait_timeout(struct mCore *c,blip_t *l,blip_t *r,unsigned mask){
    c->setKeys(c,mask);
    for(unsigned i=0;i<1600&&rd(c,2)!=REF_END;i++){
        c->runFrame(c);blip_clear(l);blip_clear(r);
    }
    printf("Fault mask %03x stage %u data %u/%u misses %u peak %u last miss %u work %u results %u/%u/%u/%u\n",mask,rd(c,2),rd(c,13),rd(c,17),rd(c,9),rd(c,8),rd(c,51),rd(c,52),rd(c,24),rd(c,25),rd(c,26),rd(c,46));
    assert(rd(c,2)==REF_END&&rd(c,13)==0&&rd(c,17)==0&&rd(c,9)==0);
    c->runFrame(c);blip_clear(l);blip_clear(r);
    assert(c->busRead16(c,0x05000000+2*191)==(31|(4<<5)|(4<<10)));
    c->setKeys(c,0);c->runFrame(c);key(c,2);
}
static void wait_result(struct mCore *c,blip_t *l,blip_t *r,unsigned idx){
    for(unsigned i=0;i<1000&&!rd(c,idx);i++){
        c->runFrame(c);blip_clear(l);blip_clear(r);
    }
    assert(rd(c,idx)==1);
}
int main(int argc,char **argv){
    assert(argc==2);check_acq();v32_lane_t s;v32_lane_start(&s,0);int re,im;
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
    menu_pick(c,V32_AUTO); /* select finite reference regression */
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
    check_trace(c,&host);
    for(unsigned i=0;i<2;i++){
        printf("Lane %u: training %u %08x; data %u %08x\n",i,rd(c,11+4*i),rd(c,12+4*i),rd(c,13+4*i),rd(c,14+4*i));
        assert(rd(c,11+4*i)==host.lane[i].train_count&&rd(c,12+4*i)==host.lane[i].train_crc&&rd(c,13+4*i)==host.lane[i].data_count&&rd(c,14+4*i)==host.lane[i].data_crc);
    }
    printf("AUTO phase masks %x/%x peak %u misses %u\n",phases[0],phases[1],rd(c,8),rd(c,9));
    assert((phases[0]&0x7ff)==0x7ff);assert((phases[1]&0x7ff)==(0x7ff&~((1<<V32_DIAL)|(1<<V32_CJ))));
    printf("Live phase masks caller %x answer %x\n",phases[0],phases[1]);
    printf("CPU %.2f%% avg, %.2f%% peak, deadlines %u; data RMS %.0f / %.0f\n",100.0*rd(c,6)/rd(c,7)/8192,100.0*rd(c,8)/8192,rd(c,9),sqrt(power[0]/data_frames),sqrt(power[1]/data_frames));
    assert(rd(c,9)==0&&rd(c,8)<8192&&power[0]>10000&&power[1]>10000);
    key(c,1);assert(rd(c,2)==REF_DIAL&&rd(c,3)<1000);key(c,2);assert(rd(c,2)==REF_READY);
    key(c,1);for(unsigned i=0;i<2000&&rd(c,2)!=REF_END;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,2)==REF_END&&rd(c,3)==count&&rd(c,4)==host.crc&&rd(c,9)==0);
    /* An actual sustained transmitter: no finite data fixture, selectable
     * DTE bit source, scrambler/filter/trellis run continuously. */
    menu_pick(c,V32_HOLD);
    blip_clear(l);blip_clear(r);c->setKeys(c,1);c->runFrame(c);c->setKeys(c,0);
    FILE *hf=fopen("build/v32-live/hold-speaker.wav","wb");assert(hf);header(hf,0);
    unsigned hf_frames=0;
    for(unsigned i=0;i<3600;i++){
        if(i==350||i==700)c->setKeys(c,4);
        if(i==351||i==701)c->setKeys(c,0);
        if(i==625)screenshot_at(video,"build/v32-live/rate-trace.ppm");
        if(i==420){
            assert(rd(c,42)==1&&tile_contains(c,0,"TRACE"));
            unsigned tx=0,rx=0;for(unsigned row=2;row<18;row++){tx|=tile_contains(c,row,"TX");rx|=tile_contains(c,row,"RX");}
            assert(tx&&rx);screenshot_at(video,"build/v32-live/trace.ppm");
        }
        if(i<700){
            short x[4096],y[4096];int n=blip_read_samples(l,x,4096,0),m=blip_read_samples(r,y,4096,0);assert(n==m);
            for(int j=0;j<n;j++){wav16(hf,x[j]);wav16(hf,y[j]);}hf_frames+=n;
        }else{blip_clear(l);blip_clear(r);}
        c->runFrame(c);
    }
    fseek(hf,0,SEEK_SET);header(hf,hf_frames);fclose(hf);
    assert(rd(c,2)==REF_DATA&&rd(c,13)>V32_DATA_SYMBOLS&&rd(c,17)>V32_DATA_SYMBOLS);
    printf("HOLD RX preliminary: phase %u/%u misses %u peak %u rate %u R %u/%u E %04x/%04x last miss at %u work %u\n",rd(c,19),rd(c,20),rd(c,9),rd(c,8),rd(c,46),rd(c,47),rd(c,48),rd(c,49),rd(c,50),rd(c,51),rd(c,52));
    assert(rd(c,19)==V32_DATA&&rd(c,20)==V32_DATA&&rd(c,9)==0);
    v32_live_t hold;v32_live_start(&hold,1);compare_hold(c,&hold);check_trace(c,&hold);
    assert(rd(c,23)==0x1ff&&rd(c,24)==1&&rd(c,25)==1&&rd(c,26)==1);
    assert(rd(c,46)==1&&rd(c,47)==2&&rd(c,48)==1&&rd(c,49)==0x999f&&rd(c,50)==0x999f);
    printf("ARM received QAM states %u/%u bytes %u/%u CRC %08x/%08x errors %u/%u\n",rd(c,53),rd(c,54),rd(c,55),rd(c,56),rd(c,57),rd(c,58),rd(c,59),rd(c,60));
    assert(rd(c,53)==QAM_DATA&&rd(c,54)==QAM_DATA&&rd(c,55)>90000&&rd(c,56)>90000&&rd(c,59)==0&&rd(c,60)==0);
    assert(rd(c,57)==expected_crc(rd(c,55),1)&&rd(c,58)==expected_crc(rd(c,56),0));
    assert(rd(c,27)==hold.rx_low.bit_count&&rd(c,28)==hold.rx_high.bit_count);
    assert(rd(c,29)==hold.rx_low.bit_crc&&rd(c,30)==hold.rx_high.bit_crc);
    assert(rd(c,31)==hold.training_start[0]&&rd(c,32)==hold.training_start[1]);
    assert(rd(c,33)==hold.rx_low.cm&&rd(c,34)==hold.rx_high.jm);
    assert(rd(c,35)==hold.rx_low.byte_crc&&rd(c,36)==hold.rx_high.byte_crc);
    assert(hold.lane[0].train_crc==V32_CALLER_TRAIN_CRC&&hold.lane[1].train_crc==V32_ANSWER_TRAIN_CRC);
    for(unsigned i=185;i<=190;i++)assert(c->busRead16(c,0x05000000+2*i)==(i==187?(31|(23<<5)|(8<<10)):(6|(31<<5)|(22<<10))));
    printf("Receiver-driven V.8: CI=%u CM=%u JM=%u CJ=%u; bits %u/%u, A/C acquisition and S both directions; native training CRCs preserved\n",
        hold.rx_low.ci,hold.rx_low.cm,hold.rx_high.jm,hold.rx_low.cj,rd(c,27),rd(c,28));
    FILE *timeline=fopen("build/v32-live/hold-times.txt","w");assert(timeline);
    fprintf(timeline,"%u %u %u %u %u %u %u %u %u %u\n",hold.ci_end,hold.ans_start,hold.ans_end,hold.cm_start,hold.cm_end,hold.cj_end,hold.jm_start,hold.jm_end,hold.training_start[0],hold.training_start[1]);fclose(timeline);
    v32_live_t ref;v32_live_start(&ref,1);
    FILE *hr=fopen("build/v32-live/hold-host.raw","wb");assert(hr);
    for(unsigned i=0;i<8192*11;i++){int8_t a,b;v32_live_next(&ref,&a,&b);fputc((uint8_t)a,hr);fputc((uint8_t)b,hr);}
    fclose(hr);
    key(c,4);assert(rd(c,42)==1);
    unsigned redraw=0;
    while((c->busRead16(c,0x04000000)&7)!=0&&redraw<30){c->runFrame(c);blip_clear(l);blip_clear(r);redraw++;}
    assert((c->busRead16(c,0x04000000)&7)==0);
    c->runFrame(c);blip_clear(l);blip_clear(r);
    assert(tile_contains(c,0,"TRACE"));unsigned data_rows=0;
    for(unsigned row=2;row<18;row++)data_rows+=tile_contains(c,row,"DTE");
    assert(data_rows>0);screenshot_at(video,"build/v32-live/trace-data.ppm");
    printf("Live data trace screen redraw %u frames; %u DTE rows visible.\n",redraw,data_rows);key(c,0x40);assert(rd(c,44)>0);
    key(c,4);assert(rd(c,42)==0);
    /* Re-align host after the UI-only controls. */
    compare_hold(c,&hold);
    unsigned before=rd(c,13),crc=rd(c,14);
    key(c,0x10);for(unsigned i=0;i<180;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,21)==V32_ALT&&rd(c,13)>before&&rd(c,14)!=crc);
    advance(&hold,rd(c,22));unsigned alt_start=(hold.lane[0].data_count-128)*6;v32_live_set_pattern(&hold,V32_ALT);compare_hold(c,&hold);assert_latest_dte(&hold,0x55);assert_latest_rx(&hold,0x55);
    key(c,0x10);for(unsigned i=0;i<180;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,21)==V32_FLAGS&&rd(c,2)==REF_DATA&&rd(c,9)==0);
    advance(&hold,rd(c,22));unsigned flags_start=(hold.lane[0].data_count-128)*6;v32_live_set_pattern(&hold,V32_FLAGS);compare_hold(c,&hold);assert_latest_dte(&hold,0x7e);assert_latest_rx(&hold,0x7e);
    printf("HOLD: %u / %u transmitted data symbols, pattern %u, %u deadline misses, worst %.2f%%; live pattern-change sample CRCs exact\n",rd(c,13),rd(c,17),rd(c,21),rd(c,9),100.0*rd(c,8)/8192);
    assert(rd(c,8)<8192&&rd(c,53)==QAM_DATA&&rd(c,54)==QAM_DATA&&rd(c,59)==0&&rd(c,60)==0);
    assert(rd(c,57)==expected_crc(rd(c,55),1)&&rd(c,58)==expected_mixed_crc(rd(c,56),alt_start,flags_start));
    printf("ARM full mixed payload: %u/%u actual decoded bytes, independent serial source CRCs %08x/%08x exact.\n",rd(c,55),rd(c,56),rd(c,57),rd(c,58));
    screenshot(video);
    unsigned before_mute=rd(c,56);
    c->setKeys(c,0x200);for(unsigned i=0;i<12;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    printf("ARM QAM mute: state %u/%u bytes %u/%u (before mute %u), errors %u/%u\n",rd(c,53),rd(c,54),rd(c,55),rd(c,56),before_mute,rd(c,59),rd(c,60));
    assert(rd(c,54)==QAM_FAIL&&rd(c,53)==QAM_DATA&&rd(c,56)<before_mute+256&&rd(c,60)==1&&rd(c,9)==0);
    c->setKeys(c,0);key(c,2);assert(rd(c,2)==REF_READY);
    /* Real input interruption: two V.8 failures, then late AC and S
     * failures. No B1/data symbols may leak out of either transmitter. */
    for(unsigned mask=0x100;mask<=0x200;mask+=0x100){
        c->setKeys(c,mask|1);c->runFrame(c);c->setKeys(c,mask);
        wait_timeout(c,l,r,mask);assert(rd(c,24)==2);
    }
    key(c,1);wait_result(c,l,r,24);wait_timeout(c,l,r,0x100);
    assert(rd(c,24)==1&&rd(c,25)==2);
    key(c,1);wait_result(c,l,r,25);wait_timeout(c,l,r,0x200);
    assert(rd(c,24)==1&&rd(c,25)==1&&rd(c,26)==2);
    puts("ARM receiver fault injection: both V.8 directions, AC acquisition, S synchronization timeout; no data or missed deadline.");
    key(c,1);
    for(unsigned i=0;i<1000&&!rd(c,48);i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,48)==1&&rd(c,50)==0);
    c->setKeys(c,0x200);
    for(unsigned i=0;i<1200&&rd(c,2)!=REF_END;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    c->runFrame(c);blip_clear(l);blip_clear(r);
    assert(rd(c,2)==REF_END&&rd(c,46)==2&&rd(c,50)==0&&rd(c,13)<=128&&rd(c,17)<=128&&rd(c,9)==0);
    assert(rd(c,49)==0x999f);c->setKeys(c,0);key(c,2);
    puts("ARM E missing after valid R: no payload, receive failure and opposite E decoded.");
    key(c,1);
    for(unsigned i=0;i<1600&&(rd(c,13)<1024||rd(c,17)<1024);i++){
        c->runFrame(c);blip_clear(l);blip_clear(r);
    }
    assert(rd(c,2)==REF_DATA&&rd(c,13)>=1024&&rd(c,17)>=1024&&rd(c,23)==0x1ff&&rd(c,9)==0);
    v32_live_start(&hold,1);v32_live_set_pattern(&hold,V32_FLAGS);compare_hold(c,&hold);assert_latest_dte(&hold,0x7e);assert_latest_rx(&hold,0x7e);
    puts("Unmuted fresh redial after all four failures: live data, host CRC exact, no reboot.");
    key(c,2);
    /* Every menu loop generates live, non-silent waveforms continuously;
     * only actual decoders create RX events. */
    for(unsigned m=V32_LOOP_CI;m<V32_MODES;m++){
        menu_pick(c,m);
        if(m==V32_LOOP_CI)screenshot_at(video,"build/v32-live/menu.ppm");
        key(c,1);assert(rd(c,1)==m&&rd(c,42)==0);
        for(unsigned i=0;i<(m==V32_LOOP_CI?1000:150);i++){
            if(m==V32_LOOP_CI&&i==200)c->setKeys(c,4);
            if(m==V32_LOOP_CI&&i==201)c->setKeys(c,0);
            c->runFrame(c);blip_clear(l);blip_clear(r);
        }
        if(m==V32_LOOP_CI){assert(rd(c,37)>256&&rd(c,39)==256&&rd(c,42)==1);key(c,4);}
        assert(rd(c,2)==(m==V32_LOOP_DATA?REF_DATA:REF_TRAIN)&&rd(c,9)==0);
        if(m>=V32_LOOP_AC&&m<V32_LOOP_B1)assert(rd(c,11)>1000&&rd(c,15)>1000);
        if(m>=V32_LOOP_B1)assert(rd(c,13)>1000&&rd(c,17)>1000);
        if(m==V32_LOOP_MENU)assert(rd(c,33)>2&&rd(c,34)>2);
        if(m==V32_LOOP_CI)assert(rd(c,23)&1);
        if(m==V32_LOOP_CJ)assert(rd(c,23)&8);
        if(m==V32_LOOP_ANS)assert(rd(c,23)&16);
        if(m==V32_LOOP_AC)assert((rd(c,23)&96)==96);
        if(m==V32_LOOP_S||m==V32_LOOP_SBAR)assert((rd(c,23)&384)==384);
        if(m>=V32_LOOP_TRN)assert((rd(c,23)&15)==0);
        if(m==V32_LOOP_R)assert(rd(c,47)&&rd(c,48)&&!rd(c,49)&&!rd(c,50));
        if(m==V32_LOOP_E)assert(rd(c,49)==0x999f&&rd(c,50)==0x999f);
        if(m==V32_LOOP_DATA){assert(rd(c,46)==1&&rd(c,53)==QAM_DATA&&rd(c,54)==QAM_DATA&&rd(c,55)>3000&&rd(c,56)>3000);
            assert(rd(c,57)==expected_crc(rd(c,55),1)&&rd(c,58)==expected_crc(rd(c,56),1));}
        v32_live_start(&hold,m);v32_live_set_pattern(&hold,V32_FLAGS);compare_hold(c,&hold);
        printf("Protocol loop %u: %u frames, trace %u events, peak %.2f%%, no audio misses.\n",m,rd(c,3),rd(c,37),100.0*rd(c,8)/8192);
        key(c,2);
    }
    /* The continuous DATA lab now starts with real R/E+B1. A missing E
     * or a later hard RX failure stops the loop, and releasing the mute
     * leads to a fresh rate/B1 preamble, never a fabricated CONNECT. */
    menu_pick(c,V32_LOOP_DATA);
    c->setKeys(c,1|0x200);c->runFrame(c);c->setKeys(c,0x200);
    for(unsigned i=0;i<90;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,61)==0&&rd(c,62)==1&&rd(c,55)==0&&rd(c,56)==0&&rd(c,9)==0);
    for(unsigned cycle=0;cycle<6;cycle++){
        c->setKeys(c,0);
        for(unsigned i=0;i<180;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
        assert(rd(c,2)==REF_DATA&&rd(c,61)==cycle+1&&rd(c,62)==0&&rd(c,53)==QAM_DATA&&rd(c,54)==QAM_DATA);
        assert(rd(c,55)>3000&&rd(c,56)>3000&&rd(c,59)==0&&rd(c,60)==0&&rd(c,9)==0);
        assert(rd(c,57)==expected_crc(rd(c,55),1)&&rd(c,58)==expected_crc(rd(c,56),1));
        printf("DATA lab recovery %u: %u/%u decoded bytes, independent CRCs exact, zero audio misses.\n",cycle+1,rd(c,55),rd(c,56));
        c->setKeys(c,cycle&1?0x100:0x200);
        for(unsigned i=0;i<30;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
        assert(rd(c,61)==cycle+1&&rd(c,62)==1&&rd(c,9)==0);
        assert(rd(c,cycle&1?53:54)==QAM_FAIL);
    }
    unsigned loss=0,restarts=0,addr=rd(c,41),head_lab=rd(c,40),count_lab=rd(c,39);
    for(unsigned i=0;i<count_lab;i++){
        unsigned meta=c->busRead32(c,addr+16*((head_lab-count_lab+i)&255)+4);
        if((meta>>8&255)==TRACE_DET){loss+=(meta>>16&255)==TRACE_LOSS;restarts+=(meta>>16&255)==TRACE_RESTART;}
    }
    assert(loss==7&&restarts==6);
    printf("DATA lab trace: %u real loss detections and %u fresh preambles.\n",loss,restarts);
    c->setKeys(c,0);key(c,2);
    /* Actual line RX mute can't manufacture logged bytes. */
    menu_pick(c,V32_LOOP_MENU);
    c->setKeys(c,1|0x200);c->runFrame(c);c->setKeys(c,0x200);
    for(unsigned i=0;i<100;i++){c->runFrame(c);blip_clear(l);blip_clear(r);}
    assert(rd(c,33)==0&&rd(c,34)>2);
    unsigned base=rd(c,41),entries=rd(c,39),head=rd(c,40),received=0;
    for(unsigned i=0;i<entries;i++){
        unsigned flags=c->busRead32(c,base+16*((head-entries+i)&255)+4);
        if((flags>>8&255)==TRACE_RX){assert((flags&255)==0&&(flags>>16&255)==TRACE_JM);received++;}
    }
    assert(received&&rd(c,9)==0);c->setKeys(c,0);key(c,2);
    puts("All 12 menu loops and muted trace controls passed.");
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
