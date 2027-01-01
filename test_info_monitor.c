/* Shift native G.711 capture onset without giving the RX any timing hint.
 * Compare CRC-valid recovered frame bodies across all sample positions. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "info_monitor.h"
#define SINE256_LINKAGE
#include "sine256.h"
static const unsigned expected_mask[]={0,4,14,14};
static const char *const expected[4][4]={
    {0,0,0,0},
    {0,0,"00006458b08141030700781e",0},
    {0,"ff2b68055610","00c0090d003727","00006458b081410300407411"},
    {0,"ffab6805ba1c","00c089fdbfaf1a","00006458b081410700201311"}
};
static int expand(unsigned u){
    unsigned c=u^255,mag=(((c&15)*8+132)<<((c>>4)&7))-132;
    int v=(mag+128)>>8;return c&128?-v:v;
}
static void load(uint8_t *data,const char *mode,const char *side){
    char path[128];snprintf(path,sizeof path,"reference/%s-%s.ulaw",mode,side);
    FILE *f=fopen(path,"rb");assert(f);assert(fread(data,1,72000,f)==72000);fclose(f);
}
int main(void){
    static uint8_t a[72000],b[72000];
    static const char *const modes[]={"v32bis","v34","v90","v92"};
    unsigned recovered=0;
    for(unsigned mode=1;mode<4;mode++){
        load(a,modes[mode],"caller");load(b,modes[mode],"answerer");
        for(unsigned delay=0;delay<14;delay++){
            for(unsigned inverted=0;inverted<2;inverted++){
                info_monitor_t m;info_monitor_init(&m,mode);
                for(unsigned n=0;n<72000;n++){
                    int x=n<delay?0:expand(a[n-delay]),y=n<delay?0:expand(b[n-delay]);
                    if(inverted){x=-x;y=-y;}
                    info_monitor_push(&m,x,y,n);
                }
                if(m.mask!=expected_mask[mode]){
                    fprintf(stderr,"mode %u delay %u invert %u mask %x expected %x\n",mode,delay,inverted,m.mask,expected_mask[mode]);
                    return 1;
                }
                for(unsigned n=0;n<4;n++)if(m.mask&(1u<<n)){
                    char got[25];unsigned count=(m.event[n].length-16+7)/8;assert(count<=12);
                    for(unsigned j=0;j<count;j++)sprintf(got+2*j,"%02x",m.event[n].body[j]);
                    assert(!strcmp(got,expected[mode][n]));recovered++;
                }
            }
        }
    }
    printf("Native monitor: 84 shifted/polarity captures, %u exact INFO bodies, no extra frames\n",recovered);
}
