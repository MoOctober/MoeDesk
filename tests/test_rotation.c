#include "pet_fresh.h"
#include "pet_rotation.h"
#include <assert.h>
int main(void){
 assert(!weather_fresh(0,-1) && weather_fresh(3599999999LL,0) && !weather_fresh(3600000000LL,0));
 rotation_t r={0};
 unsigned last=rotate_quote(&r,0,7,13);
 assert(last==6 && rotate_quote(&r,1799,7,3)==last);
 for(unsigned i=1;i<1000;i++){
   unsigned v=rotate_quote(&r,1800ULL*i,7,i);
   assert(v<7 && v!=last);
   last=v;
 }
}
