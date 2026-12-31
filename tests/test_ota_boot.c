#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include "esp_err.h"
typedef int esp_partition_t;
typedef int esp_ota_img_states_t;
#define ESP_OTA_IMG_PENDING_VERIFY 1
#define ESP_LOGW(tag,...) ((void)0)
#define pdMS_TO_TICKS(t) (t)
static esp_partition_t part;
static int state_code, delay, frames_at, confirmed, query_error;
static const esp_partition_t *esp_ota_get_running_partition(void){return &part;}
static int esp_ota_get_state_partition(const esp_partition_t *p,int *out){
    assert(p==&part);*out=state_code;return query_error;
}
static bool pet_app_frame_ready(void){return delay>=frames_at;}
static void vTaskDelay(unsigned ticks){delay+=ticks;}
static int esp_ota_mark_app_valid_cancel_rollback(void){
    assert(pet_app_frame_ready());confirmed++;return ESP_OK;
}
#include "ota_under_test.h"
int main(void){
    assert(!pending_validation(NULL)&&!pending_validation(&part));
    verify_boot();assert(!delay&&!confirmed);
    state_code=ESP_OTA_IMG_PENDING_VERIFY;
    assert(pending_validation(&part));
    frames_at=19000;
    verify_boot();assert(confirmed==1&&delay==19000);
    delay=confirmed=0;frames_at=65000;
    verify_boot();assert(!confirmed&&delay==60000);
    delay=0;query_error=ESP_FAIL;
    verify_boot();assert(!confirmed&&!delay&&!pending_validation(&part));
    puts("PASS OTA boot: normal, delayed frame, 60s timeout, state query error, HTTP pending guard");
}
