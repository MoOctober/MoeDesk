/* Exercise actual daily module with deterministic in-memory NVS, time, network and AI. */
#include <assert.h>
#include <setjmp.h>
#include "pet_daily.c"
static unsigned calls,commits;
static bool online=true,key=true,fail_commit=false;
static int64_t timestamp=120000000;
static pet_time_t now={.year=26,.mon=12,.day=23,.hour=8,.min=0};
static uint8_t stored[sizeof(daily_disk_t)];
static bool stored_valid,legacy_valid;
static daily_disk_v1_t legacy;
static jmp_buf stop;
static const char *good="[{\"type\":\"anime\",\"title\":\"夏目友人帐\",\"reason\":\"治愈\"},{\"type\":\"music\",\"title\":\"Aimer\",\"reason\":\"旋律\"},{\"type\":\"anime\",\"title\":\"狼与香辛料\",\"reason\":\"奇幻\"}]";
static const char *good_music="[{\"type\":\"anime\",\"title\":\"夏目友人帐\",\"reason\":\"治愈\"},{\"type\":\"music\",\"title\":\"Aimer\",\"reason\":\"旋律\"},{\"type\":\"music\",\"title\":\"ヨルシカ\",\"reason\":\"奇幻\"}]";
static const char *good_for(uint32_t day){daily_config_t cfg={.categories=DAILY_DEFAULT_MASK,.count=3};uint8_t quota[DAILY_TYPE_COUNT];category_plan(&cfg,day,quota);return quota[DAILY_ANIME]==2?good:good_music;}
static const char *fixture;
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *k,const void *v,size_t n){if(fail_commit)return ESP_FAIL;assert(n==sizeof stored);memcpy(stored,v,n);return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *k,void *v,size_t *n){if(!strcmp(k,"data")&&legacy_valid){assert(*n==sizeof legacy);memcpy(v,&legacy,*n);return ESP_OK;}if(strcmp(k,"data4")||!stored_valid)return ESP_FAIL;assert(*n==sizeof stored);memcpy(v,stored,*n);return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){commits++;stored_valid=true;return ESP_OK;}
void nvs_close(nvs_handle_t h){}
int64_t esp_timer_get_time(void){return timestamp;}
esp_err_t pet_rtc_read(pet_time_t *t){*t=now;return ESP_OK;}
bool pet_net_connected(void){return online;}
void pet_settings_get(pet_settings_t *s){memset(s,0,sizeof *s);strcpy(s->ai_base_url,"https://test.invalid");strcpy(s->ai_model,"test");if(key)strcpy(s->ai_api_key,"test");}
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out){*out=(void*)1;return pdPASS;}
int ulTaskNotifyTake(int clear,int ticks){longjmp(stop,1);}
cJSON *pet_ai_request(bool balance,const char *prompt,const char **error){
    assert(!balance);assert(strstr(prompt,"日系")||strstr(prompt,"旧偏好"));
    daily_disk_t d;memcpy(&d,stored,sizeof d);
    assert(d.attempt_date==daily_date(&now)); /* record persisted before API */
    calls++;
    if(!fixture){*error="mock network failure";return NULL;}
    cJSON *r=cJSON_CreateObject();cJSON_AddStringToObject(r,"reply",fixture);cJSON_AddNumberToObject(r,"tokens",123);return r;
}
static void tick_once(void){if(!setjmp(stop))run(NULL);}
int main(void){
    assert(pet_daily_start()==ESP_OK);
    daily_view_t view;pet_daily_get(&view);
    assert(view.config.enabled&&view.config.minute==480&&!view.date);
    assert(!daily_due(true,20261223,479,480,0,0));
    assert(daily_due(true,20261223,481,480,0,0));
    assert(!daily_due(true,20261223,481,480,20261223,0));
    assert(day_number(20260301)-day_number(20260228)==1);
    assert(day_number(20240301)-day_number(20240228)==2);
    fixture=good_for(daily_date(&now));now.min=59;now.hour=7;tick_once();assert(calls==0);
    now.hour=8;now.min=0;online=false;tick_once();assert(calls==0);
    online=true;key=false;tick_once();assert(calls==0);key=true;
    tick_once();assert(calls==1);pet_daily_get(&view);assert(view.date==20261223&&view.tokens==123);
    tick_once();assert(calls==1);
    memset(&disk,0,sizeof disk);assert(pet_daily_start()==ESP_OK);pet_daily_get(&view);assert(view.date==20261223);
    tick_once();assert(calls==1);
    now.day=24;fixture=NULL;tick_once();assert(calls==2);pet_daily_get(&view);assert(view.date==20261223&&view.attempt_date==20261224);
    tick_once();assert(calls==2);
    fixture=good_for(daily_date(&now));timestamp+=70000000;assert(pet_daily_refresh()==ESP_OK);tick_once();assert(calls==3);
    pet_daily_get(&view);assert(view.date==20261223&&strstr(view.message,"30 天"));
    daily_disk_t candidate=disk;
    assert(!parse("[]",&candidate,20270125));assert(!parse("{}", &candidate,20270125));
    assert(!parse("[{\"type\":\"anime\",\"title\":\"bad\"}]",&candidate,20270125));
    assert(parse(good_for(20270125),&candidate,20270125)); /* expired dedupe */
    daily_config_t c=view.config;c.enabled=0;assert(pet_daily_configure(&c)==ESP_OK);
    now.day=25;tick_once();assert(calls==3);assert(pet_daily_refresh()!=ESP_OK);
    c.enabled=1;fail_commit=true;assert(pet_daily_configure(&c)!=ESP_OK);pet_daily_get(&view);assert(!view.config.enabled);
    fail_commit=false;
    c.enabled=1;c.categories=(1u<<DAILY_CUSTOM);c.count=5;
    assert(pet_daily_configure(&c)==ESP_ERR_INVALID_ARG);
    strcpy(c.custom_topic,"摄影");assert(pet_daily_configure(&c)==ESP_OK);
    c.count=2;assert(pet_daily_configure(&c)==ESP_ERR_INVALID_ARG);
    c.count=5;c.categories=(1u<<DAILY_MOVIE)|(1u<<DAILY_TECH);
    assert(pet_daily_configure(&c)==ESP_OK);
    candidate=disk;uint8_t plan[DAILY_TYPE_COUNT];category_plan(&c,20270125,plan);
    assert(plan[DAILY_MOVIE]+plan[DAILY_TECH]==5&&plan[DAILY_MOVIE]>=2&&plan[DAILY_TECH]>=2);
    cJSON *root=cJSON_CreateArray();
    for(unsigned i=0;i<DAILY_TYPE_COUNT;i++)for(int j=0;j<plan[i];j++){
        cJSON *row=cJSON_CreateObject();char title[24];snprintf(title,sizeof title,"title %u %d",i,j);
        cJSON_AddStringToObject(row,"type",daily_type_id(i));cJSON_AddStringToObject(row,"title",title);cJSON_AddStringToObject(row,"reason","reason");cJSON_AddItemToArray(root,row);
    }
    char *five=cJSON_PrintUnformatted(root);cJSON_Delete(root);
    assert(parse(five,&candidate,20270125));assert(candidate.item_count==5);
    assert(!parse(five,&candidate,20270125));free(five);
    c.count=1;c.categories=DAILY_ALLOWED_MASK;uint8_t seen=0;
    for(unsigned i=1;i<=8;i++){category_plan(&c,20270100+i,plan);for(unsigned j=0;j<DAILY_TYPE_COUNT;j++)if(plan[j])seen|=1u<<j;}
    assert(seen==DAILY_ALLOWED_MASK);
    assert(pet_daily_configure(&c)==ESP_OK);assert(pet_daily_start()==ESP_OK);
    pet_daily_get(&view);assert(view.config.count==1&&view.config.categories==DAILY_ALLOWED_MASK&&view.item_count==3);
    /* Migrate P6.2 data, including cache, attempts and preferences. */
    legacy=(daily_disk_v1_t){.magic=LEGACY_MAGIC,.config={.enabled=1,.minute=545,.preference="旧偏好"},.date=20261223,.attempt_date=20261224,.tokens=100,.items={{"动漫标题","理由"},{"音乐标题","理由"},{"小说标题","理由"}},.history={{20261223,1234}},.cursor=1};
    stored_valid=false;legacy_valid=true;
    assert(pet_daily_start()==ESP_OK);pet_daily_get(&view);
    assert(view.config.minute==545&&view.config.count==3&&view.config.categories==DAILY_DEFAULT_MASK&&view.item_count==2&&view.attempt_date==20261224&&disk.history[0].hash==1234&&stored_valid);
    assert(pet_daily_start()==ESP_OK);pet_daily_get(&view);assert(view.date==20261223);
    /* Actual SD content file with no network/AI, quotas, persistence and auto fallback. */
    c=view.config;c.mode=1;c.count=5;c.categories=(1u<<DAILY_ANIME)|(1u<<DAILY_MUSIC);
    assert(pet_daily_configure(&c)==ESP_OK);online=false;key=false;now.day=26;now.hour=10;
    assert(pet_daily_offline_size()>0);tick_once();pet_daily_get(&view);
    assert(calls==3&&view.date==20261226&&view.item_count==5&&view.tokens==0);
    assert(pet_daily_start()==ESP_OK);pet_daily_get(&view);assert(view.config.mode==1&&view.date==20261226);
    c=view.config;c.mode=2;assert(pet_daily_configure(&c)==ESP_OK);now.day=27;tick_once();pet_daily_get(&view);
    assert(calls==3&&view.date==20261227&&view.item_count==5);
    online=true;key=true;fixture=NULL;now.day=28;tick_once();pet_daily_get(&view);
    assert(calls==4&&view.date==20261228&&view.item_count==5&&view.tokens==0);
    online=false;assert(remove(DAILY_OFFLINE_PATH)==0);now.day=29;tick_once();pet_daily_get(&view);assert(calls==4&&view.date==20261228&&view.item_count==5);
    FILE *backup=fopen(DAILY_OFFLINE_PATH ".bak","wb");assert(backup);
    for(int i=0;i<6;i++)fprintf(backup,"anime\tA%d\tTest\nmusic\tM%d\tTest\n",i,i);
    fclose(backup);
    now.day=30;tick_once();pet_daily_get(&view);
    assert(view.date==20261230&&view.item_count==5&&calls==4);
    assert(remove(DAILY_OFFLINE_PATH ".bak")==0);
    puts("PASS offline recovery from backup");
    puts("P8.3 missing pack preserves previous cache; real SD TSV, no-AI mode, persistent config, automatic fallback on unavailable AI and failed request OK");
    puts("P6.3 category quotas/rotation, custom validation, 5-item parse, count persistence and legacy migration OK");
    puts("P6.2 daily: schedule, offline, request journal, reboot persistence, failure/cache, dedupe, manual queue and disable OK");
}
