#include "up_payload_expect.h"
/* Headless mGBA regression: emulated ARM instructions, timer/FIFO audio
 * and RAM counters, independently compare with the native DSP function. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <mgba/flags.h>
#include <mgba/core/core.h>
#include <mgba/core/blip_buf.h>
#include <mgba/internal/arm/arm.h>
#include "demo.h"
#include "protocol_fixture.h"
#ifdef GBA_NEGOTIATE
#include "data_payload.h"
#include "rrc_tables.h"
extern const uint32_t up_qam_fir[25][19];
#endif
#ifdef GBA_DUPLEX
#include "font5x7.h"
#endif
#define BASE 0x02000000u
#define AUDIO_RATE 32768
#ifdef GBA_DUPLEX
#define CHANNELS 2
#else
#define CHANNELS 1
#endif
static void put16(FILE *f,unsigned v) {
    fputc(v&255,f); fputc((v>>8)&255,f);
}
static void put32(FILE *f,unsigned v) {
    put16(f,v&65535); put16(f,v>>16);
}
static void header(FILE *f,unsigned n) {
    fwrite("RIFF",1,4,f); put32(f,36+n*2*CHANNELS); fwrite("WAVEfmt ",1,8,f);
    put32(f,16); put16(f,1); put16(f,CHANNELS); put32(f,AUDIO_RATE);
    put32(f,AUDIO_RATE*2*CHANNELS); put16(f,2*CHANNELS); put16(f,16); fwrite("data",1,4,f); put32(f,n*2*CHANNELS);
}
static unsigned read32(struct mCore *c,unsigned n) {return c->busRead32(c,BASE+4*n);}
#ifdef GBA_DUPLEX
static int signal_text(struct mCore *c,unsigned lane,const char *label){
    unsigned ink=lane?5:1,n=strlen(label);
    for(unsigned j=0;j<18;j++){
        unsigned ch=j<n?(unsigned char)label[j]:' ';
        for(unsigned y=0;y<7;y++)for(unsigned x=0;x<6;x+=2){
            unsigned a=x<5&&(font5x7[ch-32][x]&(1u<<y))?ink:0;
            unsigned b=x+1<5&&(font5x7[ch-32][x+1]&(1u<<y))?ink:0;
            unsigned addr=0x06000000+2*((103+y)*120+(8+lane*120+j*6+x)/2);
            if(c->busRead16(c,addr)!=(a|(b<<8)))return 0;
        }
    }
    return 1;
}
static void screen(const color_t *v,const char *wav){
    char path[4096];snprintf(path,sizeof path,"%s.panel.ppm",wav);
    FILE *f=fopen(path,"wb");if(!f)return;
    fprintf(f,"P6\n240 160\n255\n");for(unsigned i=0;i<240*160;i++){
        fputc(v[i]&255,f);fputc((v[i]>>8)&255,f);fputc((v[i]>>16)&255,f);
    }
    fclose(f);
}
#endif
#ifdef GBA_NEGOTIATE
static int overlay_data_ok(struct mCore *core)
{
    if(read32(core,121)!=3||read32(core,122)<=1147||read32(core,123)<read32(core,122))return 0;
    unsigned at=0x03000000;
    for(unsigned p=0;p<64;p++)for(unsigned k=0;k<21;k++,at+=2)
        if(core->busRead16(core,at)!=(uint16_t)rrc_primary[p][k])return 0;
    for(unsigned n=0;n<25;n++)for(unsigned k=0;k<19;k++,at+=4)
        if(core->busRead32(core,at)!=up_qam_fir[n][k])return 0;
    unsigned src=read32(core,147),words=read32(core,122)-1147;
    if(src<0x08000000||src>0x09ffffff||!words)return 0;
    for(unsigned k=0;k<words;k++,at+=4)
        if(core->busRead32(core,at)!=core->busRead32(core,src+4*k))return 0;
    return 1;
}
#endif
int main(int argc,char **argv) {
    if(argc!=3) return 2;
    demo_t host; demo_reset(&host);
    uint32_t expected=2166136261u, count=0, peak=0;
    while(host.stage!=DONE) {
        int8_t x,y;demo_next(&host,&x,&y);
        expected=(expected^(uint8_t)x)*16777619u; count++;
        unsigned a=x<0?-x:x; if(a>peak)peak=a;
#ifdef GBA_DUPLEX
        expected=(expected^(uint8_t)y)*16777619u;
        a=y<0?-y:y;if(a>peak)peak=a;
#endif
    }
#ifdef GBA_DUPLEX
    char path[4096];
    if(snprintf(path,sizeof path,"%s.timeline.csv",argv[2])>=(int)sizeof path)return 8;
    FILE *timeline=fopen(path,"w");if(!timeline)return 8;
    fprintf(timeline,"lane,stage,start,end\n");
    call_lane_t *lanes[]={&host.caller,&host.answer};
    for(unsigned i=0;i<2;i++)
        for(unsigned j=0;j<lanes[i]->count;j++){
            call_event_t *e=&lanes[i]->e[j];
            fprintf(timeline,"%u,%u,%u,%u\n",i,e->stage,e->start,e->end);
        }
    fclose(timeline);
#endif
    struct mCore *core=mCoreFind(argv[1]);
    if(!core || !core->init(core)) return 3;
    mCoreInitConfig(core,"baud-test");
    core->opts.useBios=false; core->opts.skipBios=true;
    core->opts.sampleRate=AUDIO_RATE;
    color_t *video=calloc(240*160,sizeof(color_t)); if(!video)return 4;
    core->setVideoBuffer(core,video,240);
    if(!mCoreLoadFile(core,argv[1]))return 5;
    core->setAudioBufferSize(core,4096);
    core->reset(core);
    blip_t *left=core->getAudioChannel(core,0),*right=core->getAudioChannel(core,1);
    blip_set_rates(left,core->frequency(core),AUDIO_RATE);
    blip_set_rates(right,core->frequency(core),AUDIO_RATE);
    FILE *wav=fopen(argv[2],"wb+");if(!wav)return 6;
    header(wav,0);
    unsigned nb=0,audio_peak=0, stage=~0u;
#ifdef GBA_DUPLEX
    unsigned dil_label_frames=0,data_label_frames=0;
    unsigned dial_meter_frames=0, data_meter_frames=0, dual_phase_frames=0, dial_cpu_max=0, data_cpu_max=0, valid_ui=1;
#endif
    unsigned miss_stage[STAGES+1]={0},last_miss=0;
    /* Optional emulator-side profiling. Sample the cumulative counters
     * each video frame and restart only the peak counter. No ROM-side
     * instrumentation. A frame spanning a transition is attributed to
     * its last stage; the overall worst is still an exact block maximum. */
    int profile=getenv("BAUD_CYCLE_PROFILE")!=NULL;
    uint32_t prev_cycles=0,prev_blocks=0,profile_max=0;
    uint64_t stage_cycles[STAGES]={0};
    uint32_t stage_blocks[STAGES]={0},stage_max[STAGES]={0};
    unsigned halted_frames=0,active_frames=0;
#ifdef GBA_NEGOTIATE
    uint32_t training[4096];unsigned training_n=0,drain_done=0;
#endif
    for(unsigned frame=0;frame<2400;frame++) {
        core->runFrame(core);
        short l[4096],r[4096];
        int n=blip_read_samples(left,l,4096,0);
        int m=blip_read_samples(right,r,4096,0);
        (void)m;
        for(int i=0;i<n;i++){
            int q=l[i]; unsigned a=q<0?-q:q; if(a>audio_peak)audio_peak=a;
            put16(wav,(uint16_t)q);
#ifdef GBA_DUPLEX
            if(n!=m)return 7;
            put16(wav,(uint16_t)r[i]);
            unsigned b=r[i]<0?-r[i]:r[i];if(b>audio_peak)audio_peak=b;
#endif
            nb++;
        }
        uint32_t current=read32(core,3);
#ifdef GBA_NEGOTIATE
        if(!drain_done&&read32(core,126)==6387&&!read32(core,132)&&read32(core,140)==UP_PAYLOAD_FRAMES)drain_done=read32(core,1);
        if(!training_n&&current==DIAL&&read32(core,0)==0x42415544&&read32(core,123)){
            training_n=read32(core,123);
            if(training_n>4096)return 9;
            for(unsigned k=0;k<training_n;k++)training[k]=core->busRead32(core,0x03000000+4*k);
        }
#endif
        if(read32(core,0)==0x42415544 && current!=DONE){
            active_frames++;
            if(((struct ARMCore*)core->cpu)->halted)halted_frames++;
        }
        if(profile&&current<STAGES&&read32(core,0)==0x42415544){
            unsigned c=read32(core,13),b=read32(core,14),m=read32(core,15);
            stage_cycles[current]+=c-prev_cycles;stage_blocks[current]+=b-prev_blocks;
            if(m>stage_max[current])stage_max[current]=m;
            if(m>profile_max)profile_max=m;
            if(m>8192)printf("Expensive block %u at t=%u stage=%u pending=%u B1=%u data=%u dec=%u\n",m,read32(core,1),current,read32(core,132),read32(core,124),read32(core,126),read32(core,149));
            prev_cycles=c;prev_blocks=b;
            core->busWrite32(core,BASE+4*15,0);
        }
        unsigned miss=read32(core,4);if(current<=STAGES&&miss>=last_miss)miss_stage[current]+=miss-last_miss;last_miss=miss;
        if(read32(core,0)==0x42415544 && current!=stage) {
            stage=current;
            printf("frame %u stage %u samples %u crc %08x deadline %u\n",
                   frame,stage,read32(core,1),read32(core,2),read32(core,4));
        }
#ifdef GBA_DUPLEX
        /* Inspect the actual palette and live meter telemetry. Caller must
         * light alone during dial tone, then both during simultaneous data. */
        unsigned left_level=read32(core,17),right_level=read32(core,18),load=read32(core,19);
        valid_ui &= left_level<=12 && right_level<=12 && load<=100;
        if(read32(core,34)==DIL&&signal_text(core,1,"DIL"))dil_label_frames++;
        if(read32(core,33)==UP_DATA&&read32(core,34)==DATA&&signal_text(core,0,"31K TX LIVE")&&signal_text(core,1,"DATA 56K")){
            data_label_frames++;if(data_label_frames==10)screen(video,argv[2]);
        }
        if(current==DIAL && left_level>0 && right_level==0 &&
           core->busRead16(core,0x05000000+2*16)==(6|(31<<5)|(22<<10))){dial_meter_frames++;if(load>dial_cpu_max)dial_cpu_max=load;}
        if((current==DATA||current==UP_DATA)&&left_level>0&&right_level>0) {
            data_meter_frames++;if(load>data_cpu_max)data_cpu_max=load;
            if(core->busRead16(core,0x05000000+2*(16+5))==(6|(31<<5)|(22<<10)) &&
               core->busRead16(core,0x05000000+2*(24+5))==(31|(23<<5)|(8<<10)))dual_phase_frames++;
        }
#endif
        if(stage==DONE) break;
    }
    for(unsigned i=0;i<STAGES;i++)if(miss_stage[i])printf("Misses near stage %u: %u\n",i,miss_stage[i]);
    fseek(wav,0,SEEK_SET);header(wav,nb);fclose(wav);
    printf("host %u samples %08x peak %u; ARM %u samples %08x peak %u, deadline misses %u; audio %u samples peak %u\n",
           count,expected,peak,read32(core,1),read32(core,2),read32(core,6),read32(core,4),nb,audio_peak);
#ifndef GBA_BIS_ONLY
    printf("V.90 source %u DS0 codewords CRC %08x (expected %08x)\n",read32(core,7),read32(core,8),
#ifdef GBA_NEGOTIATE
           0xaa992036u
#else
           EXPECT_DS0_CRC
#endif
    );
    printf("Upstream RRC source %u symbols %08x (expected %u %08x)\n",read32(core,9),read32(core,10),EXPECT_UP_COUNT,EXPECT_UP_CRC);
#endif
#ifdef GBA_BIS_ONLY
    printf("V.8bis only: no V.90 symbols expected\n");
    int oracle_ok=read32(core,7)==0 && read32(core,9)==0;
#else
    int oracle_ok=read32(core,7)==EXPECT_DS0_COUNT && read32(core,8)==
#ifdef GBA_NEGOTIATE
    0xaa992036u
#else
    EXPECT_DS0_CRC
#endif
     && read32(core,9)==EXPECT_UP_COUNT && read32(core,10)==EXPECT_UP_CRC && read32(core,11)==EXPECT_DIL_CRC;
    printf("DIL codewords %u CRC %08x (expected %08x)\n",DIL_SAMPLES,read32(core,11),EXPECT_DIL_CRC);
#endif
#ifdef GBA_DUPLEX
    printf("Concurrent call samples %u (expected %u)\n",read32(core,12),host.overlap_samples);
    oracle_ok &= read32(core,12)==host.overlap_samples && host.overlap_samples>10000;
    printf("ARM V.21 RX: low %u bits %08x, high %u bits %08x; low %u bytes %08x, high %u bytes %08x\n",
           read32(core,20),read32(core,21),read32(core,22),read32(core,23),
           read32(core,24),read32(core,25),read32(core,26),read32(core,27));
    printf("Decoded V.8: CI=%u CM=%u JM=%u CJ=%u\n",read32(core,28),read32(core,29),read32(core,30),read32(core,31));
#ifdef GBA_NEGOTIATE
    for(unsigned k=0;k<4;k++){
        printf("ARM actual probe %u: comb energy %u notch energy %u\n",k,read32(core,39+k),read32(core,43+k));
        oracle_ok &= read32(core,39+k)==host.probes[k].signal && read32(core,43+k)==host.probes[k].notches;
        oracle_ok &= core->busRead16(core,0x05000000+2*(129+k))==(k<2?(6|(31<<5)|(22<<10)):(31|(23<<5)|(8<<10)));
    }
    for(unsigned k=0;k<4;k++)oracle_ok &= core->busRead16(core,0x05000000+2*(133+k))==(k<2?(6|(31<<5)|(22<<10)):(31|(23<<5)|(8<<10)));
    printf("ARM PP %u exact/%u wrong, TRN %u ones/%u wrong bits, CRCs %08x %08x\n",read32(core,51),read32(core,52),read32(core,53),read32(core,54),read32(core,55),read32(core,56));
    oracle_ok &= core->busRead16(core,0x05000000+2*137)==(6|(31<<5)|(22<<10)) && core->busRead16(core,0x05000000+2*138)==(6|(31<<5)|(22<<10));
    printf("ARM TRN1d %u exact, Jd %u CRC-valid frames, Jd prime %u zero bits, mask %08x params %x\n",read32(core,59),read32(core,61),read32(core,63),read32(core,65),read32(core,66));
    for(unsigned k=0;k<4;k++)oracle_ok &= core->busRead16(core,0x05000000+2*(139+k))==(31|(23<<5)|(8<<10));
    printf("ARM DIL %u qualified, %u wrong, %u unique, %u ambiguous, CRC %08x, %u DS0\n",read32(core,69),read32(core,70),read32(core,71),read32(core,72),read32(core,73),read32(core,74));
    oracle_ok &= read32(core,69)==120 && read32(core,69)==host.dil.good && read32(core,70)==0 && read32(core,71)==65 && read32(core,71)==host.dil.exact && read32(core,72)==55 && read32(core,72)==host.dil.ambiguous && read32(core,73)==host.dil.range_crc && read32(core,74)==DIL_SAMPLES;
    printf("ARM Phase 4 mask %x, fail %u, Ri/Ribar %u/%u, TRN2d %u/%u, MP/MPprime %u/%u, DRN %u mask %x CRCs %08x %08x %08x\n",
        read32(core,75),read32(core,76),read32(core,77),read32(core,78),read32(core,79),read32(core,80),read32(core,81),read32(core,82),read32(core,83),read32(core,84),read32(core,85),read32(core,86),read32(core,87));
    oracle_ok &= read32(core,75)==63 && !read32(core,76) && read32(core,77)==host.p4.ri_good && read32(core,78)==24 && read32(core,79)==8004 && !read32(core,80) && read32(core,81)==64 && read32(core,82)==64 && read32(core,83)==14 && read32(core,84)==0x1fff && read32(core,85)==host.p4.trn_crc && read32(core,86)==host.p4.mp_crc && read32(core,87)==host.p4.mpa_crc && read32(core,90)==3 && read32(core,99)==DATA_PAYLOAD_HASH;
    for(unsigned k=0;k<6;k++)oracle_ok &= core->busRead16(core,0x05000000+2*(143+k))==(31|(23<<5)|(8<<10));
    printf("ARM ED %u/%u B1 %u/%u data mask %x fail %u symbols %u bits %u frames %u bytes %u bad %u hash %08x stuffed %u bit hash %08x\n",
        read32(core,88),read32(core,89),read32(core,92),read32(core,93),read32(core,90),read32(core,91),read32(core,94),read32(core,95),read32(core,96),read32(core,97),read32(core,98),read32(core,99),read32(core,100),read32(core,101));
    oracle_ok &= expected==0xc5a79321u && read32(core,88)==24&&!read32(core,89)&&read32(core,90)==3&&!read32(core,91)&&read32(core,92)==2016&&!read32(core,93)&&read32(core,94)==DATA_SAMPLES&&read32(core,95)==DATA_PAYLOAD_BITS&&read32(core,96)==DATA_PAYLOAD_FRAMES&&read32(core,97)==DATA_PAYLOAD_BYTES&&!read32(core,98)&&read32(core,99)==DATA_PAYLOAD_HASH&&read32(core,100)==DATA_PAYLOAD_STUFFED&&read32(core,101)==host.data.bit_hash;
    printf("ARM upstream QAM B1 %u/%u, data %u/%u, hash %08x fail %u, queue peak %u pending %u\n",
      read32(core,124),read32(core,125),read32(core,126),read32(core,127),read32(core,128),read32(core,130),read32(core,131),read32(core,132));
    oracle_ok &= read32(core,124)==26&&!read32(core,125)&&read32(core,126)==6387&&!read32(core,127)&&read32(core,128)==UP_IQ_HASH&&!read32(core,130)&&!read32(core,132);
    printf("ARM upstream bits: %u frames %u bytes %u bad %u trellis %u flags hash %08x\n",read32(core,133),read32(core,134),read32(core,135),read32(core,136),read32(core,137),read32(core,138));
    oracle_ok &= read32(core,133)==798&&read32(core,134)==7780&&!read32(core,135)&&!read32(core,136)&&read32(core,137)==UP_RAW_FLAGS&&read32(core,138)==UP_RAW_HASH;
    printf("ARM decision FIFO peak %u pending %u\n",read32(core,148),read32(core,149));
    oracle_ok &= !read32(core,149);
    if(core->busRead32(core,BASE+0x400)==0x444d4131u)
        oracle_ok &= read32(core,131)<256&&read32(core,148)<1024;
    printf("ARM live TX %u mapped frames %u missed symbols, RX drained at %u samples\n",read32(core,145),read32(core,146),drain_done);
    oracle_ok &= read32(core,145)==800&&!read32(core,146);
    printf("ARM upstream HDLC %u frames %u payload bytes %u bad hash %08x\n",read32(core,140),read32(core,141),read32(core,142),read32(core,143));
    oracle_ok &= read32(core,140)==UP_PAYLOAD_FRAMES&&read32(core,141)==UP_PAYLOAD_BYTES&&!read32(core,142)&&read32(core,143)==UP_PAYLOAD_HASH;
    printf("IWRAM cache %u words/%u region, exact data tables %s\n",read32(core,122),read32(core,123),overlay_data_ok(core)?"PASS":"FAIL");
    oracle_ok &= training_n&&overlay_data_ok(core);
    printf("ARM upstream CP mask %x fail %u headers %08x %08x %08x\n",read32(core,115),read32(core,116),read32(core,117),read32(core,118),read32(core,119));
    oracle_ok &= read32(core,115)==7&&!read32(core,116)&&read32(core,117)==0x1fff0010&&read32(core,118)==0x1fff005a&&read32(core,119)==0x1fff805a;
    printf("ARM Ja %u CRC-valid repeats, fail %u, descriptor pair hash %08x\n",read32(core,102),read32(core,103),read32(core,104));
    oracle_ok &= read32(core,102)==3&&!read32(core,103)&&read32(core,104)==0x52c3be50u && core->busRead16(core,0x05000000+2*151)==(6|(31<<5)|(22<<10));
    printf("Receiver-driven V.8 result %u, origin %u answer %u, phase 2 starts %u\n",
           read32(core,32),host.caller_v8,host.answer_v8,host.caller.e[5].start);
    oracle_ok &= host.v8_result==1 && read32(core,32)==1 && host.info_mask==15 && read32(core,35)==15 && read32(core,36)==0 && host.probe_mask==15 && read32(core,37)==15 && read32(core,38)==0 && host.sync_mask==15 && read32(core,47)==15 && read32(core,48)==0 && host.down_mask==15 && read32(core,57)==15 && read32(core,58)==0 && read32(core,59)==20004 && read32(core,60)==0 && read32(core,61)==8 && read32(core,62)==0 && read32(core,63)==12 && read32(core,64)==0 && read32(core,65)==host.down.rate_mask && read32(core,66)==host.down.params && read32(core,67)==host.down.trn_crc && read32(core,68)==host.down.jd_crc && host.primary_mask==3 && read32(core,49)==3 && read32(core,50)==0 && read32(core,51)==200 && read32(core,52)==0 && read32(core,53)==4000 && read32(core,54)==0 && read32(core,55)==host.pp_crc && read32(core,56)==host.trn_crc &&
                 host.rx_low.ci==4 && host.rx_low.cm==5 && host.rx_high.jm==4 && host.rx_low.cj==1 &&
                 host.rx_low.bit_count==600 && host.rx_low.bit_crc==0xfe6e252a &&
                 host.rx_high.bit_count==360 && host.rx_high.bit_crc==0x7a1f5955 &&
                 host.rx_low.byte_count==48 && host.rx_low.byte_crc==0x5d4e58ac &&
                 host.rx_high.byte_count==32 && host.rx_high.byte_crc==0xf4836de5 &&
                 read32(core,20)==host.rx_low.bit_count && read32(core,21)==host.rx_low.bit_crc &&
                 read32(core,22)==host.rx_high.bit_count && read32(core,23)==host.rx_high.bit_crc &&
                 read32(core,24)==host.rx_low.byte_count && read32(core,25)==host.rx_low.byte_crc &&
                 read32(core,26)==host.rx_high.byte_count && read32(core,27)==host.rx_high.byte_crc &&
                 read32(core,28)==host.rx_low.ci && read32(core,29)==host.rx_low.cm &&
                 read32(core,30)==host.rx_high.jm && read32(core,31)==host.rx_low.cj;
#else
    oracle_ok &= read32(core,20)==420 && read32(core,21)==0xbf6a621a &&
                 read32(core,22)==270 && read32(core,23)==0xd6ac149c &&
                 read32(core,24)==32 && read32(core,25)==0x5e62a138 &&
                 read32(core,26)==24 && read32(core,27)==0x91f8b979 &&
                 read32(core,28)==4 && read32(core,29)==3 && read32(core,30)==3 && read32(core,31)==1;
#endif
    /* Check the actual four RX indicator palette entries at end of call. */
    for(unsigned j=0;j<4;j++)
        oracle_ok &= core->busRead16(core,0x05000000+2*(120+j))==
                     (j==2?(31|(23<<5)|(8<<10)):(6|(31<<5)|(22<<10)));
#endif
    if(profile)for(unsigned i=0;i<STAGES;i++)if(stage_blocks[i])
        printf("Profile %-16s %5u blocks %7.1f mean %5u peak\n",
            stage_name[i],stage_blocks[i],(double)stage_cycles[i]/stage_blocks[i],stage_max[i]);
    unsigned blocks=read32(core,14), cycles=read32(core,13), maximum=profile?profile_max:read32(core,15);
    printf("ARM cycle budget: %u blocks, %.2f%% average, %u/8192 worst (%.2f%%)\n",
           blocks,blocks?100.0*cycles/blocks/8192:0.0,maximum,100.0*maximum/8192);
    if(core->busRead32(core,BASE+0x400)==0x444d4131u){
        unsigned bursts=core->busRead32(core,BASE+0x404),work=core->busRead32(core,BASE+0x408),
                 peak_dma=core->busRead32(core,BASE+0x40c),rearms=core->busRead32(core,BASE+0x410);
        printf("DMA 16-sample budget: %u bursts, %.2f%% average, %u/32768 worst (%.2f%%), %u bank rearms\n",
               bursts,bursts?100.0*work/bursts/32768:0.0,peak_dma,100.0*peak_dma/32768,rearms);
        oracle_ok &= bursts==(count+15)/16&&peak_dma<32768&&rearms>0&&rearms<=bursts/4+1;
        if(core->busRead32(core,BASE+0x41c)==1){
            unsigned calls=core->busRead32(core,BASE+0x414),sleep=core->busRead32(core,BASE+0x418);
            printf("BIOS HALT: %u waits, %.2f%% of batch clock in HALT calls, %u/%u active video frames observed halted\n",
                   calls,bursts?100.0*sleep/bursts/32768:0.0,halted_frames,active_frames);
            /* A late batch deliberately polls to avoid a HALT/DMA race. */
            oracle_ok &= calls>bursts/2&&calls<=bursts+1&&sleep>0&&
                (uint64_t)sleep<(uint64_t)bursts*32768&&halted_frames>0;
        }else oracle_ok &= halted_frames==0;
    }
    oracle_ok &= blocks==(count+3)/4 && cycles>0 && maximum<8192;
#ifdef GBA_DUPLEX
    printf("Panel: %u refreshes, %u dial-only frames, %u dual-level frames, %u dual-data phase frames\n",
           read32(core,16),dial_meter_frames,data_meter_frames,dual_phase_frames);
    printf("Live CPU meter: dial max %u%%, simultaneous data max %u%%\n",dial_cpu_max,data_cpu_max);
    printf("Exact VRAM signal labels: %u DIL frames, %u data frames\n",dil_label_frames,data_label_frames);
    oracle_ok &= dil_label_frames>10&&data_label_frames>10;
    oracle_ok &= valid_ui && read32(core,16)>400 && dial_meter_frames>10 && data_meter_frames>50 && dual_phase_frames>50 && data_cpu_max>dial_cpu_max;
#endif
    int ok=oracle_ok && read32(core,0)==0x42415544 && read32(core,1)==count && read32(core,2)==expected &&
           read32(core,3)==DONE && read32(core,4)==0 && read32(core,6)==peak && audio_peak>100;
    if(profile){core->deinit(core);free(video);return ok?0:1;}
    /* Exercise the actual keypad controls, then repeat a complete call. */
    core->setKeys(core,1); core->runFrame(core); core->setKeys(core,0); core->runFrame(core);
    ok &= read32(core,5)==2 && read32(core,3)!=DONE;
    core->setKeys(core,2); core->runFrame(core); core->setKeys(core,0); core->runFrame(core);
    ok &= read32(core,3)==DONE && read32(core,1)<count;
    core->setKeys(core,1); core->runFrame(core); core->setKeys(core,0);
#ifdef GBA_NEGOTIATE
    unsigned restored=0;
#endif
    for(unsigned i=0;i<2400 && read32(core,3)!=DONE;i++) {
        core->runFrame(core);
        short l[4096],r[4096];
        blip_read_samples(left,l,4096,0); blip_read_samples(right,r,4096,0);
#ifdef GBA_NEGOTIATE
        if(!restored&&read32(core,3)==DIAL&&read32(core,121)==0&&read32(core,1)>1000){
            restored=1;
            for(unsigned k=0;k<training_n;k++)if(training[k]!=core->busRead32(core,0x03000000+4*k))restored=2;
        }
#endif
    }
#ifdef GBA_NEGOTIATE
    printf("IWRAM restored all %u training words and reacquired data cache: %s\n",training_n,restored==1&&overlay_data_ok(core)?"PASS":"FAIL");
    ok &= restored==1&&overlay_data_ok(core)&&read32(core,124)==26&&read32(core,126)==6387&&read32(core,128)==UP_IQ_HASH&&!read32(core,132)&&read32(core,134)==7780&&read32(core,138)==UP_RAW_HASH&&read32(core,140)==UP_PAYLOAD_FRAMES&&read32(core,141)==UP_PAYLOAD_BYTES&&!read32(core,142)&&read32(core,143)==UP_PAYLOAD_HASH;
#endif
    ok &= read32(core,5)==3 && read32(core,1)==count && read32(core,2)==expected
       && read32(core,4)==0 && read32(core,3)==DONE
       && read32(core,7)==host.source_symbols && read32(core,8)==host.source_crc
       && read32(core,9)==host.up_symbols && read32(core,10)==host.up_crc
       && read32(core,11)==host.dil_crc;
#ifdef GBA_DUPLEX
#ifdef GBA_NEGOTIATE
    ok &= read32(core,20)==host.rx_low.bit_count && read32(core,21)==host.rx_low.bit_crc &&
          read32(core,22)==host.rx_high.bit_count && read32(core,23)==host.rx_high.bit_crc &&
          read32(core,32)==1 && read32(core,35)==15 && read32(core,36)==0 &&
          read32(core,57)==15 && read32(core,58)==0 && read32(core,69)==120 && read32(core,70)==0 && read32(core,73)==host.dil.range_crc && read32(core,75)==63 && read32(core,76)==0 && read32(core,86)==host.p4.mp_crc && read32(core,87)==host.p4.mpa_crc && read32(core,90)==3 && read32(core,99)==DATA_PAYLOAD_HASH;
#else
    ok &= read32(core,20)==420 && read32(core,21)==0xbf6a621a &&
          read32(core,22)==270 && read32(core,23)==0xd6ac149c &&
          read32(core,28)==4 && read32(core,29)==3 && read32(core,30)==3 && read32(core,31)==1;
#endif
#endif
    printf("A restart / B stop / full repeat: %s\n",ok?"PASS":"FAIL");
#ifdef GBA_NEGOTIATE
    /* Actual ROM negative controls: hold either shoulder button, so the
     * corresponding receiver is muted but the other endpoint sends normally. */
    for(unsigned held=0x100;held<=0x200;held<<=1){
        core->reset(core);core->setKeys(core,held);
        for(unsigned i=0;i<1200;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,0)==0x42415544 && read32(core,32)==2)break;
        }
        int fail_ok=read32(core,32)==2 && read32(core,3)==DONE && read32(core,7)==0 &&
                    read32(core,9)==0 && read32(core,4)==0 &&
                    read32(core,29)==0 && read32(core,30)==0;
        printf("ARM closed-loop %s RX muted: V.8 timeout, no phase 2: %s\n",held==0x100?"high":"low",fail_ok?"PASS":"FAIL");
        ok &= fail_ok;
    }
    /* Mute within each INFO frame after successful V.8. Keep muted until
     * the ROM reaches its receive deadline; no scripted phase 3 allowed. */
    for(unsigned k=0;k<4;k++){
        const call_event_t *e[]={&host.caller.e[5],&host.answer.e[2],&host.caller.e[9],&host.answer.e[6]};
        core->reset(core);core->setKeys(core,0);
        for(unsigned i=0;i<1400;i++){
            if(read32(core,0)==0x42415544 && read32(core,1)>=e[k]->start-MS(20))
                core->setKeys(core,k&1?0x100:0x200);
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,36))break;
        }
        int good=read32(core,32)==1 && read32(core,36)==k+1 && !(read32(core,35)&(1u<<k)) &&
            read32(core,3)==DONE && read32(core,7)==0 && read32(core,9)==0 && read32(core,4)==0;
        printf("ARM INFO %u muted: phase 3 blocked %s\n",k,good?"PASS":"FAIL");ok &= good;
    }
    for(unsigned k=0;k<4;k++){
        const call_event_t *e[]={&host.caller.e[7],&host.caller.e[8],&host.answer.e[4],&host.answer.e[5]};
        core->reset(core);core->setKeys(core,0);
        for(unsigned i=0;i<1400;i++){
            if(read32(core,0)==0x42415544 && read32(core,1)>=e[k]->start-MS(20))
                core->setKeys(core,k<2?0x200:0x100);
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,38))break;
        }
        int good=read32(core,32)==1 && read32(core,38)==k+1 && read32(core,37)==(1u<<k)-1 &&
            read32(core,3)==DONE && read32(core,7)==0 && read32(core,9)==0 && read32(core,4)==0;
        printf("ARM probe %u muted: phase 3 blocked %s\n",k,good?"PASS":"FAIL");ok &= good;
    }
    for(unsigned k=0;k<4;k++){
        const call_event_t *e[]={&host.caller.e[10],&host.caller.e[11],&host.answer.e[7],&host.answer.e[8]};
        core->reset(core);core->setKeys(core,0);
        unsigned target=e[k]->start-(k&1?8:MS(10));
        /* Sbar is shorter than a display frame. Advance the actual ARM
         * instruction clock to the correct receive interval, after the
         * S reference has completed but before the reversal. */
        for(unsigned i=0;i<1400&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,k<2?0x200:0x100);
        for(unsigned i=0;i<200;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,48))break;
        }
        int good=read32(core,48)==k+1 && read32(core,47)==(1u<<k)-1 && read32(core,3)==DONE && read32(core,4)==0;
        printf("ARM sync %u muted: training blocked %s (mask %x fail %u)\n",k,good?"PASS":"FAIL",read32(core,47),read32(core,48));ok &= good;
    }
    for(unsigned k=0;k<2;k++){
        const call_event_t *e=&host.caller.e[12+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1400&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x200);
        for(unsigned i=0;i<200;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,50))break;
        }
        int good=read32(core,50)==k+1 && read32(core,49)==(1u<<k)-1 && read32(core,3)==DONE && read32(core,4)==0;
        printf("ARM primary %u muted: next phase blocked %s (mask %x fail %u)\n",k,good?"PASS":"FAIL",read32(core,49),read32(core,50));ok &= good;
    }
    for(unsigned k=0;k<4;k++){
        const call_event_t *e=&host.answer.e[9+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1600&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x100);
        for(unsigned i=0;i<350;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,58))break;
        }
        int good=read32(core,58)==k+1 && read32(core,57)==(1u<<k)-1 && read32(core,3)==DONE && read32(core,4)==0;
        printf("ARM downstream %u muted: next phase blocked %s (mask %x fail %u)\n",k,good?"PASS":"FAIL",read32(core,57),read32(core,58));ok &= good;
    }
    for(unsigned k=0;k<6;k++){
        const call_event_t *e=&host.answer.e[13+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1800&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x100);
        for(unsigned i=0;i<350;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,76))break;
        }
        int good=read32(core,76)==k+1 && read32(core,75)==(1u<<k)-1 && read32(core,3)==DONE && read32(core,4)==0;
        printf("ARM Phase 4 %u muted: progression blocked %s (mask %x fail %u)\n",k,good?"PASS":"FAIL",read32(core,75),read32(core,76));ok &= good;
    }
    for(unsigned k=0;k<2;k++){
        const call_event_t *e=&host.answer.e[19+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1800&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x100);
        for(unsigned i=0;i<350;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,91))break;
        }
        int good=read32(core,91)!=0 && read32(core,90)==(k?1:0) && read32(core,3)==DONE && read32(core,4)==0;
        printf("ARM B1/data %u muted: actual data blocked %s (mask %x fail %u)\n",k,good?"PASS":"FAIL",read32(core,90),read32(core,91));ok &= good;
    }
    {
        const call_event_t *e=&host.caller.e[14];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1600&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x200);
        for(unsigned i=0;i<250;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,103))break;
        }
        int good=read32(core,103)&&read32(core,50)==3&&read32(core,102)==0&&read32(core,47)==3&&read32(core,3)==DONE&&read32(core,4)==0;
        printf("ARM Ja muted: Sd/DIL blocked %s\n",good?"PASS":"FAIL");ok &= good;
    }
    for(unsigned k=0;k<3;k++){
        const call_event_t *e=&host.caller.e[19+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1800&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x200);
        for(unsigned i=0;i<250;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,116))break;
        }
        int good=read32(core,116)==k+1&&read32(core,115)==(1u<<k)-1&&read32(core,90)==0&&read32(core,3)==DONE&&read32(core,4)==0;
        printf("ARM upstream CP %u muted: progression blocked %s\n",k,good?"PASS":"FAIL");ok &= good;
    }
    for(unsigned k=0;k<2;k++){
        const call_event_t *e=&host.caller.e[23+k];
        core->reset(core);core->setKeys(core,0);
        unsigned target=e->start+4;
        for(unsigned i=0;i<1800&&read32(core,1)+200<target;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
        }
        for(unsigned i=0;i<1000000&&read32(core,1)<target;i++)core->step(core);
        core->setKeys(core,0x200);
        for(unsigned i=0;i<250;i++){
            core->runFrame(core);short l[4096],r[4096];
            blip_read_samples(left,l,4096,0);blip_read_samples(right,r,4096,0);
            if(read32(core,130))break;
        }
        int good=read32(core,130)&&read32(core,3)==DONE&&read32(core,4)==0;
        printf("ARM upstream QAM %s muted: %s\n",k?"data":"B1",good?"PASS":"FAIL");ok &= good;
    }
    core->setKeys(core,0);
#endif
    core->deinit(core);free(video);
    return ok?0:1;
}
