#ifndef BAUD_DIL_PROFILES_H
#define BAUD_DIL_PROFILES_H
#include <stdint.h>
typedef struct {
    const char *name;
    const uint8_t *h,*ref,*sp,*tp,*train,*ja;
    const uint16_t *coef,*offset;
    unsigned sp_n,tp_n,train_n,ja_n,samples,segments;
    unsigned up_trn,trn1,jd_reps,ja_reps,ja_accept;
    const uint8_t *info1a;
} dil_profile_t;
extern const dil_profile_t dil_profiles[5];
extern unsigned dil_selection;
extern const uint16_t dil_bounds[][256];
#endif
