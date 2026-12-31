#include "pet_health.h"
#include "pet_sdcard.h"
#include "pet_storage_path.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_random.h"
#include <dirent.h>
#include <errno.h>
#include <stdatomic.h>

static uint32_t boot_token;
static atomic_uint sd_state, probe_errors, misses, write_errors;

void pet_health_resource_miss(void) { atomic_fetch_add(&misses,1); }
void pet_health_write_failure(void) { atomic_fetch_add(&write_errors,1); }

/* Never mount, unmount or format here. Only the history task probes after
 * startup; USB and HTTP readers cannot block on a failing storage driver. */
void pet_health_probe(void) {
    if (!pet_sdcard_available()) {
        atomic_store(&sd_state,0);
        return;
    }
    DIR *root=opendir(PET_SD_PREFIX);
    bool ok=false;
    if (root) {
        errno=0;
        ok=readdir(root)!=NULL || errno==0; /* an empty directory is fine */
        if (closedir(root)!=0) ok=false;
    }
    if (!ok) atomic_fetch_add(&probe_errors,1);
    atomic_store(&sd_state,ok?1u:2u);
}

void pet_health_init(void) {
    boot_token=esp_random();  /* ephemeral restart marker, not device identity */
    pet_health_probe();
}

void pet_health_read(pet_health_t *out) {
    const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    *out=(pet_health_t){
        .boot=boot_token, .up=(uint32_t)(esp_timer_get_time()/1000000),
        .free=(uint32_t)heap_caps_get_free_size(caps),
        .low=(uint32_t)heap_caps_get_minimum_free_size(caps),
        .largest=(uint32_t)heap_caps_get_largest_free_block(caps),
        .sd=atomic_load(&sd_state), .io=atomic_load(&probe_errors),
        .miss=atomic_load(&misses), .wr=atomic_load(&write_errors)
    };
}
