#pragma once
#include <stdint.h>
#include <stdbool.h>
static inline bool weather_fresh(int64_t now,int64_t observed){
    return observed>=0 && now-observed<3600000000LL;
}
