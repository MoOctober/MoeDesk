#include <assert.h>
#include "pet_history.c"
void pet_health_probe(void){}
void pet_health_write_failure(void){}
bool pet_sdcard_available(void){return true;}
bool office_metrics_valid(const office_metrics_t *m){return m->cpu>=-1&&m->cpu<=100;}
void office_get(office_view_t *out){memset(out,0,sizeof *out);}
esp_err_t pet_rtc_read(pet_time_t *t){return ESP_FAIL;}
esp_err_t nvs_open(const char *s,int m,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *k,void *b,size_t *n){return ESP_FAIL;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *k,const void *b,size_t n){return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){return ESP_OK;}
void nvs_close(nvs_handle_t h){}
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out){return pdPASS;}
int main(void){
    assert(history_start()==ESP_OK&&!hist.enabled);assert(history_enable(true)==ESP_OK&&hist.enabled);
    monitor_row_t r={.date=20261229,.minute=600,.metrics={.cpu=12,.ram=34,.disk=50,.rx=12,.tx=1,.gateway_ms=3,.gateway_loss=0,.server_ms=-1,.server_loss=-1,.dns=1}};
    assert(append_row(&r));assert(owned(CUR));
    for(int i=0;i<70;i++){r.minute=600+i;assert(append_row(&r));add_row(&r);}
    assert(hist.count==60&&hist.rows[0].minute==610);
    hist.count=0;load_tail(CUR);assert(hist.count==60&&hist.rows[59].minute==669);
    FILE *f=fopen(CUR,"ab");assert(f);for(unsigned i=0;i<LOG_LIMIT;i++)fputc('x',f);fclose(f);
    assert(append_row(&r));assert(owned(PREV)&&owned(CUR));
    f=fopen(CUR,"wb");assert(f);fputs("user data\n",f);fclose(f);
    assert(!append_row(&r));assert(!owned(CUR));
    assert(history_enable(false)==ESP_OK&&!hist.enabled);
    puts("P8.7 history: opt-in, CSV sample, bounded RAM window, reload, rotation, non-owned-file protection passed");
}
