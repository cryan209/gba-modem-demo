/* Independent ROM reference oracle: read original G.711 files, expand
 * directly, compare actual ARM source CRC, progression, controls and audio. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <assert.h>
#include <mgba/flags.h>
#include <mgba/core/core.h>
#include <mgba/core/blip_buf.h>
#include "compare_audio.h"
#define BASE 0x02000000u
static unsigned rd(struct mCore *c,unsigned i){return c->busRead32(c,BASE+4*i);}
static void key(struct mCore *c,unsigned k){c->setKeys(c,k);c->runFrame(c);c->setKeys(c,0);c->runFrame(c);}
static uint8_t *load(const char *mode,const char *side,unsigned *n){
    char p[128];snprintf(p,sizeof p,"reference/%s-%s.ulaw",mode,side);
    FILE *f=fopen(p,"rb");assert(f);fseek(f,0,SEEK_END);*n=(unsigned)ftell(f);rewind(f);
    uint8_t *b=malloc(*n);assert(b&&fread(b,1,*n,f)==*n);fclose(f);return b;
}
static void screenshot(const color_t *v){FILE *f=fopen("build/compare/v92-data.ppm","wb");assert(f);fprintf(f,"P6\n240 160\n255\n");for(int i=0;i<240*160;i++){fputc(v[i]&255,f);fputc((v[i]>>8)&255,f);fputc((v[i]>>16)&255,f);}fclose(f);}
static unsigned crc_byte(unsigned h,unsigned x){return (h^x)*16777619u;}
static void wav16(FILE *f,unsigned x){fputc(x&255,f);fputc((x>>8)&255,f);}
static void wav32(FILE *f,unsigned x){wav16(f,x);wav16(f,x>>16);}
static void header(FILE *f,unsigned n){
    fwrite("RIFF",1,4,f);wav32(f,n*4+36);fwrite("WAVEfmt ",1,8,f);wav32(f,16);
    wav16(f,1);wav16(f,2);wav32(f,32768);wav32(f,131072);wav16(f,4);wav16(f,16);
    fwrite("data",1,4,f);wav32(f,n*4);
}
int main(int argc,char **argv){
    assert(argc==2);
    struct mCore *c=mCoreFind(argv[1]);assert(c&&c->init(c));mCoreInitConfig(c,"baud-compare");
    c->opts.useBios=false;c->opts.skipBios=true;c->opts.sampleRate=32768;
    color_t *video=calloc(240*160,sizeof(color_t));assert(video);
    c->setVideoBuffer(c,video,240);assert(mCoreLoadFile(c,argv[1]));
    c->setAudioBufferSize(c,4096);c->reset(c);
    blip_t *l=c->getAudioChannel(c,0),*r=c->getAudioChannel(c,1);
    blip_set_rates(l,c->frequency(c),32768);blip_set_rates(r,c->frequency(c),32768);
    for(unsigned i=0;i<30;i++)c->runFrame(c);printf("Boot: %08x stage %u mode %u\n",rd(c,0),rd(c,2),rd(c,1));assert(rd(c,0)==0x434f4d50&&rd(c,2)==REF_READY);
    const char *modes[]={"v32bis","v34","v90","v92"};
    for(unsigned i=0;i<4;i++){
        assert(rd(c,1)==i);assert(c->busRead16(c,0x05000000+2*(16+i))==(6|(31<<5)|(22<<10)));
        unsigned n,m;uint8_t *a=load(modes[i],"caller",&n),*b=load(modes[i],"answerer",&m);
        assert(n==m);unsigned crc=2166136261u;
        for(unsigned j=0;j<n;j++){crc=crc_byte(crc,a[j]);crc=crc_byte(crc,b[j]);}
        unsigned count=REF_PREFIX+(n*128+124)/125;
        char path[128];snprintf(path,sizeof path,"build/compare/%s-speaker.wav",modes[i]);
        FILE *f=fopen(path,"wb");assert(f);header(f,0);unsigned frames=0;
        unsigned seen=0,shot=0;double suml=0,sumr=0;unsigned samples=0;
        /* Clear idle audio before starting the captured iteration. */
        blip_clear(l);blip_clear(r);
        c->setKeys(c,1);c->runFrame(c);c->setKeys(c,0);
        for(unsigned j=0;j<2000;j++){
            unsigned st=rd(c,2);seen|=1u<<st;
            short x[4096],y[4096];int k=blip_read_samples(l,x,4096,0),h=blip_read_samples(r,y,4096,0);assert(k==h);
            for(int z=0;z<k;z++){wav16(f,x[z]);wav16(f,y[z]);if(st==REF_DATA){suml+=(double)x[z]*x[z];sumr+=(double)y[z]*y[z];samples++;}}frames+=k;
            if(i==3 && st==REF_DATA && !shot && samples>10000){screenshot(video);shot=1;}
            if(st==REF_END)break;c->runFrame(c);
        }
        fseek(f,0,SEEK_SET);header(f,frames);fclose(f);
        printf("%s: %u source frames, CRC %08x/%08x, %u/%u speaker samples, stages %x, %.2f%% average, %.2f%% peak, %u deadlines, data RMS %.0f/%.0f\n",
               modes[i],rd(c,10),rd(c,5),crc,rd(c,3),count,seen,
               100.0*rd(c,6)/rd(c,7)/8192,100.0*rd(c,8)/8192,rd(c,9),sqrt(suml/samples),sqrt(sumr/samples));
        assert(rd(c,2)==REF_END&&rd(c,10)==n&&rd(c,5)==crc&&rd(c,3)==count&&rd(c,9)==0);
        assert((seen&0x3e)==0x3e&&rd(c,7)>0&&rd(c,8)<8192&&suml>10000&&sumr>10000);
        /* Reset/start and stop work mid-call. */
        key(c,1);assert(rd(c,2)==REF_DIAL&&rd(c,3)<1000);
        key(c,2);assert(rd(c,2)==REF_READY);unsigned t=rd(c,3);c->runFrame(c);assert(rd(c,3)==t);
        key(c,0x80);assert(rd(c,1)==((i+1)&3));
        free(a);free(b);
    }
    key(c,0x40);assert(rd(c,1)==3);key(c,0x80);assert(rd(c,1)==0);
    c->deinit(c);free(video);puts("All four actual ARM playback modes, selection wrapping and controls passed.");return 0;
}
