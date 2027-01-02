#include "nds_shared.h"
#define CH(n) (0x04000400u+(n)*16u)
#define SCNT(n) REG32(CH(n))
#define SSAD(n) REG32(CH(n)+4)
#define STMR(n) REG16(CH(n)+8)
#define SPNT(n) REG16(CH(n)+10)
#define SLEN(n) REG32(CH(n)+12)
#define SOUND_RATE 2045u /* 16.756 MHz / 2045, ~8192 Hz */
static void channel(unsigned ch,volatile int8_t *buffer,unsigned pan)
{
    SCNT(ch)=0;
    SSAD(ch)=(uint32_t)(uintptr_t)buffer;
    STMR(ch)=(uint16_t)-SOUND_RATE;
    SPNT(ch)=0;SLEN(ch)=NDS_RING/4;
    SCNT(ch)=0x88000000u|(pan<<16)|127u; /* signed PCM8, repeat, start */
}
static unsigned pm_byte(unsigned b){
    REG16(0x040001c2)=b;
    while(REG16(0x040001c0)&0x80){}
    return REG16(0x040001c2)&255;
}
static void enable_amp(void){
    /* Preserve both backlights and LED state; never set shutdown. */
    REG16(0x040001c0)=0x8802;pm_byte(0x80);
    REG16(0x040001c0)=0x8002;unsigned current=pm_byte(0);
    REG16(0x040001c0)=0;
    if(current&0x80)return; /* invalid read */
    REG16(0x040001c0)=0x8802;pm_byte(0);
    REG16(0x040001c0)=0x8002;pm_byte((current&0x3c)|1);
    REG16(0x040001c0)=0;
}
void nds_audio_main(void)
{
    REG32(0x04000208)=0;
    REG16(0x04000304)|=1;enable_amp();
    REG16(0x04000500)=0x807f;
    REG16(0x04000504)=0x0200;
    for(unsigned n=0;n<16;n++)SCNT(n)=0;
    while(SH.magic!=NDS_MAGIC||!SH.ready){}
    REG16(0x04000102)=0;REG16(0x04000106)=0;
    REG16(0x04000100)=(uint16_t)-(2*SOUND_RATE);
    REG16(0x04000104)=0;REG16(0x04000106)=0x84; /* TM1 cascades sample ticks */
    channel(0,SH.left,0);channel(1,SH.right,127);
    REG16(0x04000102)=0x80;
    SH.playing=1;
    uint16_t previous=0;uint32_t position=0;
    for(;;){
        uint16_t now=REG16(0x04000104);
        if(now!=previous){position+=(uint16_t)(now-previous);previous=now;SH.read=position;}
    }
}
