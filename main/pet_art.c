#include "pet_art.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stdatomic.h>
static atomic_uint rev;
static bool ready;
static const char *keys[]={"A","B","C"};
void art_init(void){
    ready=nvs_flash_init_partition("portraits")==ESP_OK;
}
uint32_t art_revision(void){return atomic_load(&rev);}
esp_err_t art_store(unsigned id,const uint8_t *data,size_t n){
    if(!ready || id>2 || (data?n!=(id==2?4512:5460):n!=0)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t e=nvs_open_from_partition("portraits","art",NVS_READWRITE,&h);
    if(e!=ESP_OK)return e;
    e=data?nvs_set_blob(h,keys[id],data,n):nvs_erase_key(h,keys[id]);
    if(!data && e==ESP_ERR_NVS_NOT_FOUND)e=ESP_OK;
    if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);
    if(e==ESP_OK)atomic_fetch_add(&rev,1);
    return e;
}
bool art_read(unsigned id,uint8_t *data){
    nvs_handle_t h;
    if(!ready || id>2 || nvs_open_from_partition("portraits","art",NVS_READONLY,&h)!=ESP_OK)return false;
    size_t want=id==2?4512:5460,n=want;
    bool ok=nvs_get_blob(h,keys[id],data,&n)==ESP_OK && n==want;
    nvs_close(h);
    return ok;
}
