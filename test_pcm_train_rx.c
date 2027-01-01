/* Independent GPC/differential codeword source, speaker-style sample
 * smoothing/hold; then exact raw G.711 native and optional Eicon oracles. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "pcm_train_rx.h"
#define TRN 2040
static unsigned rng=84729;
static unsigned random32(void){rng=rng*1664525u+1013904223u;return rng;}
static unsigned crc_update(unsigned crc,unsigned bit){
    return (crc>>1)^(((crc^bit)&1u)?0x8408u:0u);
}
static void frame(uint8_t bits[72],unsigned mask,unsigned params,unsigned fault){
    memset(bits,0,72);
    for(unsigned j=0;j<17;j++)bits[j]=1;
    for(unsigned j=0;j<22;j++)bits[18+j+(j>=16)]=(mask>>j)&1;
    for(unsigned j=0;j<4;j++)bits[47+j]=(params>>j)&1;
    if(fault==5)bits[41]=1; /* reserved even if CRC matches */
    unsigned crc=0xffff;
    for(unsigned j=18;j<=33;j++)crc=crc_update(crc,bits[j]);
    for(unsigned j=35;j<=50;j++)crc=crc_update(crc,bits[j]);
    for(unsigned j=0;j<16;j++)bits[52+j]=(crc>>j)&1;
}
static void test(unsigned trial,unsigned fault){
    uint8_t bits[72],alt[72];unsigned mask=fault==6?0:(random32()&0x3fffffu)|1;
    unsigned params=((trial%3)+1)*4+(trial&3);
    frame(bits,mask,params,fault);frame(alt,mask^2,params,0);
    unsigned reg=0,prev=0;
    int prev1=-30,prev2=30;
    pcm_train_rx_t r;pcm_train_init(&r);
    for(unsigned stage=0;stage<4;stage++){
        unsigned len=stage==0?TRN:stage==1?216:stage==2?12:1;
        int8_t samples[TRN];
        if(stage)pcm_train_enter(&r,stage);
        for(unsigned j=0;j<len;j++){
            unsigned b=stage==0?1:stage==1?(fault==3&&j>=72?alt[j%72]:bits[j%72]):0;
            if(fault==2&&stage==1&&j==55)b^=1; /* stale CRC */
            if(fault==4&&stage==2&&j==6)b^=1;
            unsigned c=(b^(reg>>22)^(reg>>17))&1;
            reg=((reg<<1)|c)&0x7fffff;
            unsigned sign=stage==0?c:(prev^c);prev=sign;
            int amp=12+(int)(trial%7)*4+(int)(j%5)-2;
            int v=sign?amp:-amp;
            if(fault==1&&stage==0&&j==580)v=-v;
            samples[j]=(int8_t)((v+6*prev1+prev2)/8);
            prev2=prev1;prev1=v;
        }
        for(unsigned n=0;n<(len*128+124)/125;n++){
            int v=samples[n*125/128];
            pcm_train_push(&r,v);
        }
    }
    if(!fault){
        assert(r.trn_good==TRN&&!r.trn_bad);
        assert(r.frames==3&&!r.frame_bad&&r.frame_pos==0);
        assert(r.prime_good==12&&!r.prime_bad);
        assert(r.rate_mask==mask&&r.params==params);
    }else if(fault==1)assert(r.trn_bad);
    else if(fault==4)assert(r.prime_bad);
    else assert(r.frame_bad);
}
static int linear(unsigned u){unsigned c=u^255,mag=(((c&15)*8+132)<<((c>>4)&7))-132;return c&128?-(int)mag:(int)mag;}
static void native(const char *path,unsigned length,unsigned frames,unsigned params,unsigned prime)
{
    static uint8_t d[250000];FILE *f=fopen(path,"rb");assert(f);
    unsigned count=(unsigned)fread(d,1,sizeof d,f);fclose(f);
    unsigned start=0;
    /* Locate exact six-symbol Sd/Sbar without preprogrammed timing. */
    for(unsigned i=0;i+432+length+frames*72+12<=count;i++){
        int w=linear(d[i]);if(w<100)continue;
        int pat[]={w,0,w,-w,0,-w};unsigned j=0;
        for(;j<432;j++)if(linear(d[i+j])!=(j<384?pat[j%6]:-pat[j%6]))break;
        if(j==432){start=i+432;break;}
    }
    assert(start);
    pcm_train_rx_t r;pcm_train_init(&r);
    for(unsigned j=0;j<length;j++)pcm_train_symbol(&r,PCM_RX_TRN,linear(d[start+j]));
    assert(r.trn_good==length&&!r.trn_bad);
    for(unsigned j=0;j<frames*72;j++)pcm_train_symbol(&r,PCM_RX_JD,linear(d[start+length+j]));
    assert(r.frames==frames&&!r.frame_bad&&r.rate_mask==0x3fffff&&r.params==params);
    if(prime){
        for(unsigned j=0;j<12;j++)pcm_train_symbol(&r,PCM_RX_PRIME,linear(d[start+length+frames*72+j]));
        assert(r.prime_good==12&&!r.prime_bad);
    }
    printf("%s: %u TRN exact, %u CRC-valid Jd, params %x, %u J'd zeros\n",path,length,frames,r.params,r.prime_good);
}
int main(int argc,char **argv){
    for(unsigned k=0;k<24;k++)for(unsigned fault=0;fault<=6;fault++)test(k,fault);
    puts("24 independent masks/gains, 48960 TRN bits, 72 valid Jd frames, 288 J'd zeros, 144 negative controls");
    native("reference/v90-answerer.ulaw",20004,7,4,1);
    native("reference/v92-answerer.ulaw",20004,6,4,0);
    if(argc==2){
        char path[1024];snprintf(path,sizeof path,"%s/call1-connect-32000.ulaw",argv[1]);
        native(path,30000,13,12,1);
        snprintf(path,sizeof path,"%s/call3-connect-42666.ulaw",argv[1]);native(path,30000,14,12,1);
    }
}
