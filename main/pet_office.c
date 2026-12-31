#include "pet_office.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "esp_timer.h"
#include <string.h>
static SemaphoreHandle_t mutex;
static office_config_t config;
static office_metrics_t metrics;
static uint32_t revision=1;
static int64_t received;
static bool received_once;
static bool valid_text(const char *s){
    const unsigned char *p=(const unsigned char*)s;
    if(!memchr(s,0,OFFICE_TEXT))return false;
    for(size_t i=0;p[i];){
        unsigned char c=p[i];unsigned len=c<128?1:c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
        if(c<32||c==127||!len||i+len>=OFFICE_TEXT)return false;
        for(unsigned j=1;j<len;j++)if(!p[i+j]||(p[i+j]&0xc0)!=0x80)return false;
        if((c==0xe0&&p[i+1]<0xa0)||(c==0xed&&p[i+1]>=0xa0)||(c==0xf0&&p[i+1]<0x90)||(c==0xf4&&p[i+1]>=0x90))return false;
        i+=len;
    }return true;
}
bool office_valid(const office_config_t *c){
    if(!c||c->magic!=OFFICE_MAGIC||c->topic>2||c->offset>=12||c->done>=32||!valid_text(c->meeting))return false;
    for(unsigned i=0;i<OFFICE_TASKS;i++)if(!valid_text(c->tasks[i])||(!c->tasks[i][0]&&(c->done&(1u<<i))))return false;
    return true;
}
static bool range(int n,int max){return n>=-1&&n<=max;}
static bool probe(int ms,int loss){return range(ms,60000)&&range(loss,100)&&((loss==-1||loss==100)?ms==-1:ms>=0);}
bool office_metrics_valid(const office_metrics_t *m){
    return m&&range(m->cpu,100)&&range(m->ram,100)&&range(m->disk,100)&&range(m->rx,10000000)&&range(m->tx,10000000)&&
        probe(m->gateway_ms,m->gateway_loss)&&probe(m->server_ms,m->server_loss)&&range(m->dns,1);
}
esp_err_t office_init(void){
    mutex=xSemaphoreCreateMutex();if(!mutex)return ESP_ERR_NO_MEM;
    memset(&config,0,sizeof config);config.magic=OFFICE_MAGIC;
    nvs_handle_t h;
    if(nvs_open("office7",NVS_READONLY,&h)==ESP_OK){
        office_config_t c;size_t n=sizeof c;
        if(nvs_get_blob(h,"config",&c,&n)==ESP_OK&&n==sizeof c&&office_valid(&c))config=c;
        nvs_close(h);
    }
    memset(&metrics,0xff,sizeof metrics);received_once=false;return ESP_OK;
}
void office_get(office_view_t *out){
    xSemaphoreTake(mutex,portMAX_DELAY);
    out->config=config;out->metrics=metrics;out->revision=revision;
    int64_t age=esp_timer_get_time()-received;
    out->age_s=received_once&&age>=0?(int)(age/1000000LL):-1;
    out->fresh=received_once&&age>=0&&age<OFFICE_TTL*1000000LL;
    xSemaphoreGive(mutex);
}
bool office_same_board(const office_config_t *a,const office_config_t *b){
    if(!a||!b||a->done!=b->done||strcmp(a->meeting,b->meeting))return false;
    for(unsigned i=0;i<OFFICE_TASKS;i++)if(strcmp(a->tasks[i],b->tasks[i]))return false;
    return true;
}
esp_err_t office_save(const office_config_t *c){
    if(!office_valid(c))return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;esp_err_t e=nvs_open("office7",NVS_READWRITE,&h);if(e!=ESP_OK)return e;
    e=nvs_set_blob(h,"config",c,sizeof *c);if(e==ESP_OK)e=nvs_commit(h);nvs_close(h);
    if(e==ESP_OK){xSemaphoreTake(mutex,portMAX_DELAY);config=*c;revision++;xSemaphoreGive(mutex);}
    return e;
}
bool office_push(const office_metrics_t *m){
    if(!office_metrics_valid(m))return false;
    xSemaphoreTake(mutex,portMAX_DELAY);if(!received_once||memcmp(&metrics,m,sizeof *m))revision++;
    metrics=*m;received=esp_timer_get_time();received_once=true;xSemaphoreGive(mutex);return true;
}
