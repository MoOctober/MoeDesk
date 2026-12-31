#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "pet_layout.h"
typedef struct {bool active; unsigned index; uint64_t next;} rotation_t;
static inline unsigned rotate_quote(rotation_t *r,uint64_t now,unsigned count,uint32_t entropy){
    if(!r->active || now>=r->next){
        r->index=r->active && count>1?(r->index+1+entropy%(count-1))%count:entropy%count;
        r->next=now+1800;
        r->active=true;
    }
    return r->index;
}

static inline unsigned rotation_layout(unsigned base,bool cycle,uint64_t now){return cycle?(base+now/1800)%PET_HOME_LAYOUTS:base;}
