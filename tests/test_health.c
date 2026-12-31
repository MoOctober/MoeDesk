#include "pet_health.h"
#include "pet_storage_path.h"
#include "esp_heap_caps.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdbool.h>
static bool mounted=false;
bool pet_sdcard_available(void){return mounted;}
int64_t esp_timer_get_time(void){return 604800000001LL;}
uint32_t esp_random(void){return 54321u;}
size_t heap_caps_get_free_size(unsigned caps){assert(caps==6);return 52000;}
size_t heap_caps_get_minimum_free_size(unsigned caps){assert(caps==6);return 31000;}
size_t heap_caps_get_largest_free_block(unsigned caps){assert(caps==6);return 17000;}
int main(void){
    pet_health_t h;
    pet_health_init();pet_health_read(&h);
    assert(!h.sd&&!h.io&&h.boot==54321&&h.up==604800);
    assert(h.free==52000&&h.low==31000&&h.largest==17000);
    mounted=true;
    for(int i=0;i<3;i++)pet_health_probe();
    pet_health_read(&h);
    assert(h.sd==2&&h.io==3);
    assert(mkdir(PET_SD_PREFIX,0700)==0);
    pet_health_probe();pet_health_read(&h);assert(h.sd==1&&h.io==3);
    assert(rmdir(PET_SD_PREFIX)==0);
    pet_health_read(&h);assert(h.sd==1); /* status reads use cached probe */
    pet_health_probe();pet_health_resource_miss();pet_health_write_failure();
    pet_health_read(&h);assert(h.sd==2&&h.io==4&&h.wr==1&&h.miss==1);
    puts("PASS health: internal memory counters, 7-day uptime, absent SD, probe failure and recovery, cached snapshots");
}
