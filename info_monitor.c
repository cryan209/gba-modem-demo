#include "info_monitor.h"
#if defined(__arm__) && !defined(__APPLE__)
#define COLD __attribute__((section(".romtext"),noinline))
#else
#define COLD
#endif
COLD void info_monitor_init(info_monitor_t *m,unsigned mode)
{
    m->mode=mode;m->mask=m->mute=0;
    /* V.34: caller 1200 / answerer 2400. V.90/V.92: reverse the roles. */
    for(unsigned n=0;n<INFO_GROUPS;n++){
        unsigned hz=(mode==1?!(n&1):(n&1))?1200:2400;
        unsigned len=n==0?49:n==1?(mode==1?49:62):n==2?(mode==1?109:70):(mode==1?70:109);
        m->event[n].stamp=0;m->event[n].length=0;
        for(unsigned i=0;i<12;i++)m->event[n].body[i]=0;
        if(mode)for(unsigned p=0;p<INFO_TIMINGS;p++)info_rx_init(&m->rx[n][p],8000,hz,len,p*2400);
    }
}
void info_monitor_push(info_monitor_t *m,int a,int b,uint32_t stamp)
{
    /* Phase 2 capture scan window is a broad nine seconds, not
     * a precomputed frame onset or a capture-specific bit pattern. */
    if(!m->mode||stamp>=72000||m->mask==15)return;
    for(unsigned n=0;n<INFO_GROUPS;n++){
        if(m->mask&(1u<<n))continue;
        unsigned lane=n&1;
        int sample=(m->mute&(1u<<lane))?0:(lane?b:a);
        for(unsigned p=0;p<INFO_TIMINGS;p++){
            info_rx_t *r=&m->rx[n][p];
            info_rx_push(r,sample);
            if(!r->valid)continue;
            m->mask|=1u<<n;
            m->event[n].stamp=stamp;
            m->event[n].length=r->target+16;
            for(unsigned i=0;i<12;i++)m->event[n].body[i]=r->body[i];
            break;
        }
    }
}
