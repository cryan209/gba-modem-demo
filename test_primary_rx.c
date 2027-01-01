/* Independent continuous floating-point RRC transmitter. The receive
 * code never sees these symbols or the carrier's initial phase. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include "modem_tones.h"
#include "primary_rx.h"
#include "protocol_fixture.h"
#define PI 3.14159265358979323846
#define PP_N 288
#define TRN_N 2048
static uint32_t seed=1234567;
static unsigned random32(void){seed=seed*1664525u+1013904223u;return seed;}
static double pulse(double t){
    const double a=.12;
    if(fabs(t)<1e-9)return 1+a*(4/PI-1);
    if(fabs(fabs(t)-1/(4*a))<1e-9)return a/sqrt(2)*((1+2/PI)*sin(PI/(4*a))+(1-2/PI)*cos(PI/(4*a)));
    return (sin(PI*t*(1-a))+4*a*t*cos(PI*t*(1+a)))/(PI*t*(1-16*a*a*t*t));
}
static void test(unsigned trial,unsigned fault){
    double x[PP_N+TRN_N],y[PP_N+TRN_N];unsigned reg=0;
    for(unsigned k=0;k<PP_N;k++){
        unsigned n=k%48;
        x[k]=PP_IQ[n][0]/16383.0;y[k]=PP_IQ[n][1]/16383.0;
        if(fault==1&&k>=96&&k<144)x[k]=-x[k],y[k]=-y[k];
    }
    for(unsigned k=PP_N;k<PP_N+TRN_N;k++){
        unsigned idx=0;
        for(unsigned bit=0;bit<2;bit++){
            unsigned b=(1^(reg>>22)^(reg>>4))&1;reg=((reg<<1)|b)&0x7fffff;idx|=b<<bit;
        }
        x[k]=(idx>=2?1:-1)*sqrt(.5);y[k]=(idx==1||idx==2?1:-1)*sqrt(.5);
        if(fault==2&&k==PP_N+512)x[k]=-x[k];
    }
    unsigned pp_samples=(PP_N*64+24)/25,trn_samples=(TRN_N*64+24)/25;
    double amp=25+trial%6*3,phi=trial*.375;
    primary_rx_t r;primary_rx_init(&r);
    for(unsigned n=0;n<pp_samples+trn_samples;n++){
        if(n==pp_samples)primary_rx_trn(&r);
        double tt=n*25.0/64-10,ri=0,rq=0;
        int guess=(int)floor(tt);
        for(int k=guess-11;k<=guess+11;k++){
            if(k<0||k>=PP_N+TRN_N)continue;
            double symtime=k<PP_N?k*64.0/25:pp_samples+(k-PP_N)*64.0/25;
            double delay=(n-symtime)*25.0/64-10;
            if(fabs(delay)<=10.5){double w=pulse(delay);ri+=w*x[k];rq+=w*y[k];}
        }
        double theta=2*PI*1828.571428571*n/8192+phi;
        int sample=(int)lrint(amp*(ri*cos(theta)-rq*sin(theta)))+(int)(random32()%3)-1;
        if(sample>127)sample=127;if(sample< -128)sample=-128;
        if(fault==3&&n<pp_samples)sample=0; /* missing PP */
        if(fault==4&&n>=pp_samples)sample=0; /* missing TRN */
        primary_rx_push(&r,sample);
    }
    unsigned pp_ok=r.lock&&r.pp_good>=192&&!r.pp_bad,trn_ok=r.trn_good>=3950&&!r.trn_bad;
    if(!fault){
        if(!(pp_ok&&trn_ok))fprintf(stderr,"trial %u PP %u/%u TRN %u/%u\n",trial,r.pp_good,r.pp_bad,r.trn_good,r.trn_bad);
        assert(pp_ok&&trn_ok);
        assert(r.pp_good==200&&r.trn_good==4000);
    }else if(fault==1||fault==3)assert(!pp_ok);
    else assert(!trn_ok);
}
#ifdef GBA_NEGOTIATE
/* Independent floating-point primary transmitter including differential
 * Ja. Change a valid training U-code and regenerate its CRC; verify that
 * actual received hashes change, rather than comparing TX fixture bits. */
static unsigned ja_crcbit(unsigned crc,unsigned b){return (crc>>1)^(((crc^b)&1)?0x8408:0);}
static void ja_crc(uint8_t *b){
    unsigned c=65535;
    for(unsigned i=18;i<1241;i++)if(i!=34&&(i<51||(i-51)%17))c=ja_crcbit(c,b[i]);
    for(unsigned i=0;i<16;i++)b[1242+i]=(c>>i)&1;
}
static void test_ja(unsigned trial,unsigned fault)
{
    enum { JN=1260, JS=3*630+32, ALL=PP_N+TRN_N+JS };
    double x[ALL],y[ALL];
    uint8_t a[JN],b[JN];unsigned reg=0,last=0;
    for(unsigned k=0;k<JN;k++)a[k]=b[k]=JA_BITS[k];
    /* Modify seven-bit training values, retaining the Table 12 framing. */
    a[222+(trial%7)]^=1;ja_crc(a);
    for(unsigned k=0;k<JN;k++)b[k]=a[k];
    b[239]^=1;ja_crc(b);
    if(fault==1)a[1246]^=1;
    uint32_t hash=2166136261u;
    for(unsigned k=0;k<JN;k+=2)hash=(hash^(a[k]|a[k+1]<<1))*16777619u;
    for(unsigned k=0;k<PP_N;k++){
        x[k]=PP_IQ[k%48][0]/16383.0;y[k]=PP_IQ[k%48][1]/16383.0;
    }
    for(unsigned k=PP_N;k<ALL;k++){
        unsigned idx=0,ja=k>=PP_N+TRN_N;
        for(unsigned bit=0;bit<2;bit++){
            unsigned p=ja?(k-PP_N-TRN_N)*2+bit:0;
            unsigned plain=ja?((fault==2&&p>=JN)?b[p%JN]:a[p%JN]):1;
            unsigned z=(plain^(reg>>22)^(reg>>4))&1;reg=((reg<<1)|z)&0x7fffff;idx|=z<<bit;
        }
        if(ja)idx=(idx+last)&3;last=idx;
        x[k]=(idx>=2?1:-1)*sqrt(.5);y[k]=(idx==1||idx==2?1:-1)*sqrt(.5);
    }
    unsigned pp_samples=(PP_N*64+24)/25,trn_samples=(TRN_N*64+24)/25,jastart=pp_samples+trn_samples;
    double amp=29+trial%5*3,phi=trial*.413;
    primary_rx_t r;primary_rx_init(&r);
    for(unsigned n=0;n<jastart+(JS*64+24)/25&&!r.ja_bad&&r.ja_frames<3;n++){
        if(n==pp_samples)primary_rx_trn(&r);
        if(n==jastart)primary_rx_ja(&r);
        double tt=n*25.0/64-10,ri=0,rq=0;int guess=(int)floor(tt);
        for(int k=guess-12;k<=guess+12;k++){
            if(k<0||k>=ALL)continue;
            double symtime=k<PP_N?k*64.0/25:k<PP_N+TRN_N?pp_samples+(k-PP_N)*64.0/25:jastart+(k-PP_N-TRN_N)*64.0/25;
            double delay=(n-symtime)*25.0/64-10;
            if(fabs(delay)<=10.5){double w=pulse(delay);ri+=w*x[k];rq+=w*y[k];}
        }
        double theta=2*PI*1828.571428571*n/8192+phi;
        int sample=(int)lrint(amp*(ri*cos(theta)-rq*sin(theta)))+(int)(random32()%3)-1;
        if(sample>127)sample=127;if(sample< -128)sample=-128;
        if(fault==3&&n>=jastart+20)sample=0;
        primary_rx_push(&r,sample);
    }
    if(!fault){assert(!r.ja_bad&&r.ja_frames==3&&r.ja_first_hash==hash&&r.trn_good==4032&&!r.trn_bad);}
    else assert(r.ja_bad||r.ja_frames!=3);
}
#endif
int main(void){
    for(unsigned n=0;n<16;n++)for(unsigned fault=0;fault<5;fault++)test(n,fault);
    puts("16 independent carrier phases/gains: 3200 exact PP symbols, 64000 exact descrambled TRN bits, 64 malformed/muted controls");
#ifdef GBA_NEGOTIATE
    for(unsigned n=0;n<12;n++)for(unsigned f=0;f<4;f++)test_ja(n,f);
    puts("12 independent varied Ja descriptors/carriers: 36 CRC-valid repeats, 36 CRC/inconsistent/mute controls");
#endif
}
