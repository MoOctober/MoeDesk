#include "pet_history.h"
#include "pet_sdcard.h"
#include "pet_health.h"
#include <errno.h>
#include "pet_storage_path.h"
#include "pet_daily.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define LOG_LIMIT (512*1024)
#define CUR PET_SD_PREFIX "/moedesk-monitor.csv"
#define PREV PET_SD_PREFIX "/moedesk-monitor-prev.csv"
#define HEADER "date,minute,cpu,ram,disk,rx,tx,gateway_ms,gateway_loss,server_ms,server_loss,dns\n"
static SemaphoreHandle_t mutex;
static monitor_history_t hist;
static bool owned(const char *p){
    FILE *f=fopen(p,"rb");if(!f)return false;char b[sizeof HEADER];bool ok=fgets(b,sizeof b,f)&&!strcmp(b,HEADER);fclose(f);return ok;
}
static bool append_row(const monitor_row_t *r){
    if(!pet_sdcard_available())return false;
    struct stat st;
    bool fresh=false;
    if(stat(CUR,&st)==0){
        if(!S_ISREG(st.st_mode)||!owned(CUR))return false;
        if(st.st_size>=LOG_LIMIT){
            if(stat(PREV,&st)==0) {
                if(!S_ISREG(st.st_mode)||!owned(PREV)||unlink(PREV)!=0)return false;
            } else if(errno!=ENOENT)return false;
            if(rename(CUR,PREV)!=0)return false;
            fresh=true;
        }
    } else {
        if(errno!=ENOENT)return false; /* I/O errors must not be treated as an empty file */
        fresh=true;
    }
    FILE *f=fopen(CUR,"ab");if(!f)return false;bool ok=true;
    if(fresh)ok=fputs(HEADER,f)>=0;
    const office_metrics_t *m=&r->metrics;
    if(ok)ok=fprintf(f,"%lu,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",(unsigned long)r->date,r->minute,m->cpu,m->ram,m->disk,m->rx,m->tx,m->gateway_ms,m->gateway_loss,m->server_ms,m->server_loss,m->dns)>0;
    if(fclose(f)!=0)ok=false;
    return ok;
}
static void add_row(const monitor_row_t *r){
    if(hist.count==HISTORY_WINDOW){memmove(hist.rows,hist.rows+1,(HISTORY_WINDOW-1)*sizeof *hist.rows);hist.count--;}
    hist.rows[hist.count++]=*r;
}
static void load_tail(const char *p){
    if(!owned(p))return;
    FILE *f=fopen(p,"rb");if(!f)return;
    if(fseek(f,0,SEEK_END)!=0){fclose(f);return;}long size=ftell(f);
    // At most 16KiB per file. Skip the first partial line when seeking.
    long start=size>16384?size-16384:0;if(fseek(f,start,SEEK_SET)!=0){fclose(f);return;}
    char b[200];if(start)fgets(b,sizeof b,f);
    while(fgets(b,sizeof b,f)){
        monitor_row_t r={0};unsigned long date;office_metrics_t *m=&r.metrics;
        if(sscanf(b,"%lu,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",&date,&r.minute,&m->cpu,&m->ram,&m->disk,&m->rx,&m->tx,&m->gateway_ms,&m->gateway_loss,&m->server_ms,&m->server_loss,&m->dns)==12&&date>=20000101&&date<=20991231&&r.minute<1440&&office_metrics_valid(m)){
            r.date=(uint32_t)date;add_row(&r);
        }
    }fclose(f);
}
static void history_task(void *arg){
    (void)arg;
    while(1){
        vTaskDelay(pdMS_TO_TICKS(60000));
        pet_health_probe();
        xSemaphoreTake(mutex,portMAX_DELAY);
        bool enabled=hist.enabled;
        xSemaphoreGive(mutex);
        if(!enabled)continue;
        office_view_t v;office_get(&v);pet_time_t t;
        if(!v.fresh||pet_rtc_read(&t)!=ESP_OK||!daily_date(&t))continue;
        monitor_row_t r={.date=daily_date(&t),.minute=t.hour*60+t.min,.metrics=v.metrics};
        /* This task is the sole history writer. Do not hold the RAM lock
         * over FAT operations. An already-started write may finish on disable. */
        bool written=append_row(&r);
        xSemaphoreTake(mutex,portMAX_DELAY);
        if(written)add_row(&r);
        else { hist.failures++; pet_health_write_failure(); }
        xSemaphoreGive(mutex);
    }
}
esp_err_t history_start(void){
    mutex=xSemaphoreCreateMutex();if(!mutex)return ESP_ERR_NO_MEM;memset(&hist,0,sizeof hist);
    nvs_handle_t h;
    if(nvs_open("history8",NVS_READONLY,&h)==ESP_OK){
        uint8_t b=0;size_t n=1;if(nvs_get_blob(h,"enabled",&b,&n)==ESP_OK&&n==1&&b==1)hist.enabled=true;nvs_close(h);
    }
    if(pet_sdcard_available()){load_tail(PREV);load_tail(CUR);}
    if(xTaskCreate(history_task,"history",4096,NULL,2,NULL)!=pdPASS){mutex=NULL;return ESP_ERR_NO_MEM;}return ESP_OK;
}
esp_err_t history_enable(bool enabled){
    if(!mutex)return ESP_ERR_INVALID_STATE;
    nvs_handle_t h;esp_err_t e=nvs_open("history8",NVS_READWRITE,&h);
    if(e!=ESP_OK)return e;
    uint8_t b=enabled;
    e=nvs_set_blob(h,"enabled",&b,1);
    if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);
    if(e==ESP_OK){xSemaphoreTake(mutex,portMAX_DELAY);hist.enabled=enabled;xSemaphoreGive(mutex);}return e;
}
void history_get(monitor_history_t *out){
    if(!mutex){memset(out,0,sizeof *out);return;}
    xSemaphoreTake(mutex,portMAX_DELAY);*out=hist;xSemaphoreGive(mutex);
}
