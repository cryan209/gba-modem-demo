/* Headless ARM926 benchmark of the actual demo DSP, not a complete
 * adaptive modem. No GBA DMA, display or relocation model. The mapper
 * is explicitly measured even though the cartridge prepares it early.
 * Two seconds of generated data, both full-resolution line streams
 * compared directly against the independent native build. */
#include "modem_tones.h"
#include "data_rx.h"
#include "up_qam_rx.h"
#include "up_payload_expect.h"
#include "data_payload.h"
#include "protocol_fixture.h"
#include <stdint.h>
#define UP_N ((UP_DATA_N*64+24)/25)
#define B1_N ((UP_B1_N*64+24)/25)
#define DN_N ((DATA_SAMPLES*8192+7999)/8000)
#define DB1_N ((288*8192+7999)/8000)
static modem_tones_t txu,txd;
static up_qam_rx_t upr;
static data_rx_t dnr;
static int16_t up[B1_N+UP_N],down[DB1_N+DN_N];
uint32_t result[16];
static unsigned hash(const int16_t *p,unsigned n){
 unsigned h=2166136261u; for(unsigned i=0;i<n;i++)h=(h^(uint16_t)p[i])*16777619u; return h;
}
void prepare(void){
 tones_reset(&txu);tones_enter(&txu,DONE);tones_enter(&txu,UP_E);
 for(unsigned k=0;k<stage_samples[UP_E];k++)tones_render(&txu);
 tones_enter(&txu,UP_B1);
 for(unsigned k=0;k<B1_N;k++){tones_render(&txu);up[k]=txu.line_value;}
 tones_enter(&txu,UP_DATA);
#if defined(__arm__) && !defined(__APPLE__)
 tones_overlay_reset();
#endif
 tones_reset(&txd);tones_enter(&txd,B1D);
 for(unsigned k=0;k<DB1_N;k++){tones_render(&txd);down[k]=txd.line_value;}
 tones_enter(&txd,DATA);
}
void mapper(void){
#if defined(__arm__) && !defined(__APPLE__)
 while(tones_prep_up(&txu)){}
 result[14]=tones_up_prepared();
#endif
}
void tx_up(void){for(unsigned k=0;k<UP_N;k++){tones_render(&txu);up[B1_N+k]=txu.line_value;}}
void tx_down(void){for(unsigned k=0;k<DN_N;k++){tones_render(&txd);down[DB1_N+k]=txd.line_value;}}
void rx_up(void){
 up_qam_init(&upr);
#if defined(__arm__) && !defined(__APPLE__)
 for(unsigned k=0;k<B1_N+UP_N;k++)up[k]>>=4;
 while(1){
   if(upr.symbol==128){upr.next_q=((B1_N+35u)<<5)|10u;upr.rot=0;}
   unsigned n=upr.next_q>>5,frac=upr.next_q&31;
   if(n>=B1_N+UP_N)break;
   up_qam_observe(&upr,&up[n],frac);
   upr.next_q+=frac<14?107:50;
   while(up_qam_drain_decision(&upr)){}
 }
#else
 for(unsigned k=0;k<B1_N;k++)up_qam_push(&upr,up[k]);
 up_qam_data(&upr);
 for(unsigned k=0;k<UP_N;k++)up_qam_push(&upr,up[B1_N+k]);
#endif
 result[0]=upr.good;result[1]=upr.hash;result[2]=upr.bits.bytes;result[3]=upr.bits.hash;result[4]=upr.bits.hdlc.frames;result[5]=upr.bits.hdlc.bytes;result[6]=upr.bits.hdlc.hash;
 result[7]=upr.failed+upr.bad+upr.b1_bad+upr.bits.bad+upr.bits.trellis_bad+upr.bits.hdlc.bad;
}
void rx_down(void){
 data_rx_init(&dnr);
 for(unsigned k=0;k<DB1_N;k++)data_rx_push(&dnr,down[k]);
 data_rx_enter(&dnr);
 for(unsigned k=0;k<DN_N;k++)data_rx_push(&dnr,down[DB1_N+k]);
 data_rx_flush(&dnr);
 result[8]=dnr.frames;result[9]=dnr.bytes;result[10]=dnr.byte_hash;result[11]=dnr.failed+dnr.b1_bad+dnr.bad_frames;
}
void hashes(void){result[12]=hash(up,B1_N+UP_N);result[13]=hash(down,DB1_N+DN_N);}
#if defined(__arm__) && !defined(__APPLE__)
void *memset(void *p,int v,unsigned n){unsigned char *b=p;for(unsigned i=0;i<n;i++)b[i]=v;return p;}
void __aeabi_memclr4(void *p,unsigned n){memset(p,0,n);}
void __aeabi_memclr(void *p,unsigned n){memset(p,0,n);}
#else
#include <stdio.h>
int main(int argc,char **argv){
 prepare();mapper();tx_up();tx_down();hashes();
 if(argc==2){
    FILE *f=fopen(argv[1],"wb");if(!f)return 2;
    if(fwrite(up,sizeof up,1,f)!=1||fwrite(down,sizeof down,1,f)!=1||fclose(f))return 3;
 }
 rx_up();rx_down();
 for(unsigned i=0;i<16;i++)printf("%08x ",result[i]);puts("");return 0;}
#endif
