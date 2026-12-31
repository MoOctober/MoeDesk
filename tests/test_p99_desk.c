/* Host stand-ins only. Actual board handlers are included by tools/test_p99.py. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "pet_history_json.h"
#include "cJSON.h"
#include "nvs.h"
int cJSON_IsBool(const cJSON *);
int cJSON_IsTrue(const cJSON *);
int cJSON_IsObject(const cJSON *);
cJSON *cJSON_GetArrayItem(const cJSON *,int);
static int writes;
static bool fail_commit;
static int64_t now=1234000;
int64_t esp_timer_get_time(void){return now;}
esp_err_t nvs_open(const char *s,int m,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *s,const void *p,size_t n){writes++;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *s,void *p,size_t *n){return ESP_FAIL;}
esp_err_t nvs_commit(nvs_handle_t h){return fail_commit?ESP_FAIL:ESP_OK;}
void nvs_close(nvs_handle_t h){}
typedef const char httpd_req_t;
static int guard(httpd_req_t *req){return ESP_OK;}
static bool body_ok(httpd_req_t *req,cJSON **out){*out=cJSON_Parse(req);return *out!=NULL;}
static int send_ok(httpd_req_t *r){return 200;}
static int office_get_handler(httpd_req_t *r){return 200;}
static int send_error(httpd_req_t *r,int code,const char *msg){return code;}
#include "desk_handlers.h"
static char message[20000];
static unsigned calls,used,stop_at;
static bool emit(void *ctx,const char *data,size_t n){
    assert(n>0&&n<=1024&&used+n<sizeof message);
    if(++calls==stop_at)return false;
    memcpy(message+used,data,n);used+=n;message[used]=0;return true;
}
static void check_history(void){
    monitor_history_t v={.enabled=false,.failures=0,.count=0};
    assert(history_write_json(&v,emit,NULL));
    assert(!strcmp(message,"{\"enabled\":false,\"failures\":0,\"rows\":[]}"));
    v.enabled=true;v.failures=UINT32_MAX;v.count=HISTORY_WINDOW;
    for(unsigned i=0;i<v.count;i++)v.rows[i]=(monitor_row_t){
        .date=20261230,.minute=1380+i,
        .metrics={.cpu=i,.ram=100,.disk=-1,.rx=10000000,.tx=9999999,
                  .gateway_ms=60000,.gateway_loss=67,.server_ms=-1,.server_loss=100,.dns=0}};
    calls=used=0;
    assert(history_write_json(&v,emit,NULL)&&calls>1);
    cJSON *obj=cJSON_Parse(message);assert(obj);
    cJSON *rows=cJSON_GetObjectItemCaseSensitive(obj,"rows");
    assert(cJSON_GetArraySize(rows)==60);
    for(int i=0;i<60;i++){
        cJSON *row=cJSON_GetArrayItem(rows,i);
        const int expected[]={i,100,-1,10000000,9999999,60000,67,-1,100,0};
        for(int j=0;j<10;j++)assert(cJSON_GetObjectItemCaseSensitive(row,office_keys[j])->valueint==expected[j]);
        assert(cJSON_GetObjectItemCaseSensitive(row,"minute")->valueint==1380+i);
        assert(cJSON_GetObjectItemCaseSensitive(row,"date")->valueint==20261230);
    }
    cJSON_Delete(obj);
    calls=used=0;stop_at=3;assert(!history_write_json(&v,emit,NULL)&&calls==3);
    v.count++;assert(!history_write_json(&v,emit,NULL));
    puts("PASS C history: 0 and 60 rows, exact column order/values, failed chunk abort, size guard");
}
#define SLOT "{\"text\":\"\",\"done\":false}"
#define BOARD(text) "\"tasks\":[{\"text\":\"" text "\",\"done\":false}," SLOT "," SLOT "," SLOT "," SLOT "],\"meeting\":\"\""
#define POST(text,base) "{\"op\":\"board\"," BOARD(text) ",\"base\":{" BOARD(base) "}}"
int main(void){
    assert(office_init()==ESP_OK);
    assert(office_post_handler(POST("第一项",""))==200&&writes==1);
    assert(office_post_handler(POST("第一项",""))==200&&writes==1);
    assert(office_post_handler(POST("覆盖",""))==409&&writes==1);
    assert(office_post_handler("{\"op\":\"board\"," BOARD("损坏") ",\"base\":{}}")==400&&writes==1);
    office_metrics_t m={.cpu=57};
    assert(office_push(&m));
    assert(office_post_handler(POST("第二项","第一项"))==200&&writes==2);
    assert(office_post_handler("{\"op\":\"board\"," BOARD("旧版") "}")==200&&writes==3);
    assert(office_post_handler(POST("一二三四五六七八九十一二三四五六七八九十一二三四五","旧版"))==400&&writes==3);
    fail_commit=true;
    assert(office_post_handler(POST("写入失败","旧版"))==400&&writes==4);
    office_view_t v;office_get(&v);assert(!strcmp(v.config.tasks[0],"旧版")&&v.metrics.cpu==57);
    assert(v.fresh&&v.age_s==0);
    now+=44999999;office_get(&v);assert(v.fresh&&v.age_s==44);
    now++;office_get(&v);assert(!v.fresh&&v.age_s==45);
    puts("PASS C board POST: overlapping edits, retry, invalid base, telemetry, legacy, UTF-8 limit, failed commit");
    check_history();
}
