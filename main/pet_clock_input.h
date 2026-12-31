#pragma once
#include <stdbool.h>
/* Validate the full Gregorian date before sending the 2-digit year to RTC. */
static inline bool pet_clock_valid(unsigned year,unsigned mon,unsigned day,unsigned hour,unsigned min,unsigned sec){
    static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(year<2000||year>2099||mon<1||mon>12||hour>23||min>59||sec>59)return false;
    unsigned max=days[mon-1]+(mon==2&&year%4==0);
    return day>=1&&day<=max;
}
