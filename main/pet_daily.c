#include "pet_daily.h"
#include "pet_ai.h"
#include "pet_settings.h"
#include "pet_net.h"
#include "pet_storage_path.h"
#ifdef ESP_PLATFORM
#include "pet_sdcard.h"
#endif
#include <sys/stat.h>
#include "cJSON.h"
#include "nvs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAILY_MAGIC 0x44363301u
#define LEGACY_MAGIC 0x44363201u
#define HISTORY 150
#define LEGACY_HISTORY 90
typedef struct {uint32_t date,hash;} history_t;
typedef struct {
    uint32_t magic;
    daily_config_t config;
    uint32_t date,attempt_date,tokens;
    uint8_t item_count;
    daily_item_t items[DAILY_MAX_ITEMS];
    history_t history[HISTORY];
    unsigned cursor;
} daily_disk_t;
static daily_disk_t disk;
static SemaphoreHandle_t mutex;
static TaskHandle_t worker;
static bool busy,manual;
static uint32_t revision=1;
static int64_t last_start;
static char message[128]="等待每日更新时间";
/* Exact P6.2 on-flash layout; keep a separate key for rollback compatibility. */
typedef struct {uint8_t enabled;uint16_t minute;char preference[DAILY_PREF_BYTES];} legacy_config_t;
typedef struct {char title[DAILY_TITLE_BYTES];char reason[DAILY_REASON_BYTES];} legacy_item_t;
typedef struct {
    uint32_t magic;legacy_config_t config;
    uint32_t date,attempt_date,tokens;
    legacy_item_t items[3];
    history_t history[LEGACY_HISTORY];unsigned cursor;
} daily_disk_v1_t;
static bool config_valid(const daily_config_t *c);
static esp_err_t save(const daily_disk_t *value){
    nvs_handle_t h;
    esp_err_t e=nvs_open("daily62",NVS_READWRITE,&h);
    if(e!=ESP_OK)return e;
    e=nvs_set_blob(h,"data4",value,sizeof *value);
    if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);
    return e;
}
static void lock(void){xSemaphoreTake(mutex,portMAX_DELAY);}
static void unlock(void){xSemaphoreGive(mutex);}
static void msg(const char *s){if(strcmp(message,s)){snprintf(message,sizeof message,"%s",s);revision++;}}
static bool ready(void){
    pet_settings_t s;pet_settings_get(&s);
    return pet_net_connected()&&s.ai_base_url[0]&&s.ai_model[0]&&s.ai_api_key[0];
}
void pet_daily_get(daily_view_t *out){
    lock();memset(out,0,sizeof *out);
    out->config=disk.config;out->date=disk.date;out->attempt_date=disk.attempt_date;out->tokens=disk.tokens;
    out->item_count=disk.item_count;memcpy(out->items,disk.items,sizeof out->items);out->busy=busy||manual;
    out->revision=revision;memcpy(out->message,message,sizeof message);
    unlock();
}
esp_err_t pet_daily_configure(const daily_config_t *c){
    if(!config_valid(c))return ESP_ERR_INVALID_ARG;
    lock();
    if(busy||manual){unlock();return ESP_ERR_INVALID_STATE;}
    daily_disk_t *next=malloc(sizeof *next);
    if(!next){unlock();return ESP_ERR_NO_MEM;}
    *next=disk;next->config=*c;
    esp_err_t e=save(next);
    if(e==ESP_OK){disk=*next;msg(c->enabled?"设置已保存，下次生成生效":"每日推荐已关闭");revision++;}
    free(next);unlock();xTaskNotifyGive(worker);return e;
}
esp_err_t pet_daily_refresh(void){
    pet_time_t t;
    if(pet_rtc_read(&t)!=ESP_OK||!daily_date(&t))return ESP_ERR_INVALID_STATE;
    lock();
    if(!disk.config.enabled||(!disk.config.mode&&!ready())||busy||manual||(last_start&&esp_timer_get_time()-last_start<60000000)){
        unlock();return ESP_ERR_INVALID_STATE;
    }
    manual=true;msg("已加入生成队列");unlock();xTaskNotifyGive(worker);return ESP_OK;
}
/* FNV-1a over exact normalized title (ASCII case folded; spaces ignored). */
static uint32_t hash(const char *s,unsigned type){
    uint32_t h=2166136261u^type;
    for(;*s;s++){unsigned char c=*s;if(c==' '||c=='\t')continue;if(c>='A'&&c<='Z')c+=32;h=(h^c)*16777619u;}
    return h?h:1;
}
static unsigned day_number(uint32_t n){
    unsigned y=n/10000,m=n/100%100,d=n%100;
    if(m<1||m>12||d<1||d>31)return 0;
    if(m<=2){y--;m+=12;}
    return 365*y+y/4-y/100+y/400+(153*(m-3)+2)/5+d;
}
static bool valid_text(const char *value,size_t cap,bool required){
    if(!value||!memchr(value,0,cap))return false;
    const unsigned char *p=(const unsigned char *)value;
    size_t n=strlen(value);bool nonspace=false;
    for(size_t i=0;i<n;){
        unsigned c=p[i],len=1;
        if(c<32||c==127)return false;
        if(c>=128){
            len=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
            if(!len||i+len>n)return false;
            for(unsigned j=1;j<len;j++)if((p[i+j]&0xc0)!=0x80)return false;
            if((c==0xe0&&p[i+1]<0xa0)||(c==0xed&&p[i+1]>=0xa0)||(c==0xf0&&p[i+1]<0x90)||(c==0xf4&&p[i+1]>=0x90))return false;
        }
        if(c!=' ')nonspace=true;
        i+=len;
    }
    return !required||nonspace;
}
static bool config_valid(const daily_config_t *c){
    return c&&c->enabled<=1&&c->mode<=2&&c->minute<1440&&daily_count_valid(c->count)&&c->categories&& !(c->categories & ~DAILY_ALLOWED_MASK)&&
           valid_text(c->preference,sizeof c->preference,false)&&
           valid_text(c->custom_topic,sizeof c->custom_topic,c->mode!=1&&(c->categories&(1u<<DAILY_CUSTOM))!=0);
}
static bool copy_text(char *dst,size_t cap,const cJSON *v){
    if(!cJSON_IsString(v)||!v->valuestring)return false;
    const char *src=v->valuestring;
    /* cJSON supplies a NUL-terminated allocation, so do not memchr beyond it. */
    size_t n=strlen(src);
    if(n>=cap||!valid_text(src,n+1,true))return false;
    memcpy(dst,src,n+1);return true;
}
/* Balanced category allocation. When total < selected, rotate the starting
 * slot by calendar day; when total >= selected, every category appears,
 * and extra slots rotate. Full multiples use stable menu ordering. */
static void category_plan(const daily_config_t *c,uint32_t today,uint8_t plan[DAILY_TYPE_COUNT]){
    unsigned selected[DAILY_TYPE_COUNT],n=0;memset(plan,0,DAILY_TYPE_COUNT);
    for(unsigned i=0;i<DAILY_TYPE_COUNT;i++)if(c->categories&(1u<<i))selected[n++]=i;
    if(!n)return;
    unsigned offset=c->count%n?day_number(today)%n:0;
    for(unsigned i=0;i<c->count;i++)plan[selected[(offset+i)%n]]++;
}
static bool parse(const char *reply,daily_disk_t *next,uint32_t today){
    const char *end=NULL;
    cJSON *root=cJSON_ParseWithOpts(reply,&end,true);
    if(!root)return false;
    unsigned count=next->config.count;
    bool ok=daily_count_valid(count)&&cJSON_IsArray(root)&&cJSON_GetArraySize(root)==count;
    daily_item_t items[DAILY_MAX_ITEMS]={0};uint32_t hashes[DAILY_MAX_ITEMS]={0};
    uint8_t quota[DAILY_TYPE_COUNT];category_plan(&next->config,today,quota);
    unsigned slot=0;cJSON *row=NULL;
    cJSON_ArrayForEach(row,root){
        if(!ok||slot>=count)break;
        cJSON *type=cJSON_GetObjectItemCaseSensitive(row,"type");
        unsigned i;
        for(i=0;i<DAILY_TYPE_COUNT;i++)if(cJSON_IsString(type)&&!strcmp(type->valuestring,daily_type_id(i)))break;
        if(i==DAILY_TYPE_COUNT||!quota[i]||!copy_text(items[slot].title,sizeof items[slot].title,cJSON_GetObjectItemCaseSensitive(row,"title"))||
          !copy_text(items[slot].reason,sizeof items[slot].reason,cJSON_GetObjectItemCaseSensitive(row,"reason"))){ok=false;break;}
        quota[i]--;items[slot].type=i;hashes[slot]=hash(items[slot].title,i);
        for(unsigned j=0;j<slot;j++)if(hashes[j]==hashes[slot]||!strcmp(items[j].title,items[slot].title)){ok=false;break;}
        unsigned now=day_number(today);
        for(unsigned j=0;j<HISTORY;j++){
            unsigned old=day_number(next->history[j].date);
            if(next->history[j].hash==hashes[slot]&&old&&now>=old&&now-old<30){ok=false;break;}
        }
        slot++;
    }
    if(ok&&slot==count){
        /* Stable order by category. Keep the associated hash with each item. */
        for(unsigned a=1;a<count;a++)for(unsigned b=a;b>0&&items[b].type<items[b-1].type;b--){
            daily_item_t temp=items[b];items[b]=items[b-1];items[b-1]=temp;
            uint32_t h=hashes[b];hashes[b]=hashes[b-1];hashes[b-1]=h;
        }
        memcpy(next->items,items,sizeof items);next->item_count=count;next->date=today;
        for(unsigned i=0;i<count;i++){
            next->history[next->cursor%HISTORY]=(history_t){today,hashes[i]};
            next->cursor=(next->cursor+1)%HISTORY;
        }
    }else ok=false;
    cJSON_Delete(root);return ok;
}
static char *make_prompt(const daily_disk_t *next,uint32_t today){
    uint8_t quota[DAILY_TYPE_COUNT];category_plan(&next->config,today,quota);
    char allocation[400]={0},prior[sizeof(next->items)/2+32]={0};
    size_t used=0;
    for(unsigned i=0;i<DAILY_TYPE_COUNT;i++)if(quota[i]){
        int n=snprintf(allocation+used,sizeof allocation-used,"%s(%s)=%u;",daily_type_id(i),daily_type_label(i),(unsigned)quota[i]);
        if(n<0||(size_t)n>=sizeof allocation-used)return NULL;
        used+=(size_t)n;
    }
    used=0;
    for(unsigned i=0;i<next->item_count&&i<DAILY_MAX_ITEMS;i++){
        int n=snprintf(prior+used,sizeof prior-used,"%s%s",i?" / ":"",next->items[i].title);
        if(n<0||(size_t)n>=sizeof prior-used)return NULL;
        used+=(size_t)n;
    }
    const size_t cap=3000;char *prompt=malloc(cap);
    if(!prompt)return NULL;
    int n=snprintf(prompt,cap,
        "今天%lu。生成每日精选，共%u项。必须严格按分类配额（type、中文含义=数量）：%s。"
        "兴趣偏好：%s。自定义主题：%s。避免重复上次标题：%s。"
        "作品类推荐真实存在的作品，音乐注明歌手。冷知识仅选可核验常识。"
        "科技资讯只提供有把握的技术知识或背景，不声称是实时或今日新闻，不虚构新发布。"
        "custom仅按用户主题推荐。不要虚构信息或重复标题。只输出JSON数组，不要Markdown，恰好%u个对象。"
        "每项包含type（必须是配额中的英文ID）、title（最多24个汉字）、reason（最多36个汉字）。"
        "使用常用中文或日文假名，不使用emoji、链接、控制字符或生僻异体字。例：[{\"type\":\"anime\",\"title\":\"作品名\",\"reason\":\"推荐理由\"}]。",
        (unsigned long)today,next->config.count,allocation,next->config.preference,
        next->config.custom_topic[0]?next->config.custom_topic:"无",prior,next->config.count);
    if(n<0||(size_t)n>=cap){free(prompt);return NULL;}return prompt;
}
/* Fixed SD root filename, bounded streaming, no loading the complete pack into RAM.
 * Format: type<TAB>title<TAB>reason, UTF-8, LF/CRLF. */
#ifndef DAILY_OFFLINE_PATH
#define DAILY_OFFLINE_PATH PET_SD_PREFIX "/moedesk-offline.tsv"
#endif
static uint32_t pack_size(const char *path){
#ifdef ESP_PLATFORM
    if(!pet_sdcard_available())return 0;
#endif
    struct stat st;return stat(path,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=8*1024*1024?(uint32_t)st.st_size:0;
}
uint32_t pet_daily_offline_size(void){return pack_size(DAILY_OFFLINE_PATH);}
static bool offline_generate(daily_disk_t *next,uint32_t today,const char *path){
    if(!pack_size(path))return false;
    FILE *f=fopen(path,"rb");if(!f)return false;
    uint8_t quota[DAILY_TYPE_COUNT],starts[DAILY_TYPE_COUNT];category_plan(&next->config,today,quota);
    unsigned count=0;for(unsigned i=0;i<DAILY_TYPE_COUNT;i++){starts[i]=count;count+=quota[i];}
    uint64_t rank[DAILY_MAX_ITEMS];uint32_t hashes[DAILY_MAX_ITEMS]={0};daily_item_t items[DAILY_MAX_ITEMS]={0};
    for(unsigned i=0;i<DAILY_MAX_ITEMS;i++)rank[i]=UINT64_MAX;
    /* Compute the 30-day filter once, rather than converting every history date per SD row. */
    unsigned day=day_number(today),recent_count=0;uint32_t recent_hashes[HISTORY];
    for(unsigned j=0;j<HISTORY;j++){unsigned old=day_number(next->history[j].date);
        if(old&&day>=old&&day-old<30&&next->history[j].hash)recent_hashes[recent_count++]=next->history[j].hash;}
    char line[320];unsigned rows=0;bool complete=true;
    while(fgets(line,sizeof line,f)){
        size_t n=strlen(line);
        if(++rows>100000){complete=false;break;}
        if((rows%128)==0)vTaskDelay(1);
        if(!n||line[n-1]!='\n'){if(!feof(f)){int c;while((c=fgetc(f))!=EOF&&c!='\n'){}continue;}}
        while(n&&(line[n-1]=='\n'||line[n-1]=='\r'))line[--n]=0;
        char *title=strchr(line,'\t');if(!title)continue;*title++=0;
        char *reason=strchr(title,'\t');if(!reason)continue;*reason++=0;
        unsigned type;for(type=0;type<DAILY_TYPE_COUNT;type++)if(!strcmp(line,daily_type_id(type)))break;
        if(type==DAILY_TYPE_COUNT||!quota[type]||strlen(title)>=DAILY_TITLE_BYTES||strlen(reason)>=DAILY_REASON_BYTES||
           !valid_text(title,strlen(title)+1,true)||!valid_text(reason,strlen(reason)+1,true))continue;
        uint32_t h=hash(title,type);bool recent=false,duplicate=false;
        for(unsigned i=0;i<count;i++)if(hashes[i]==h||!strcmp(items[i].title,title))duplicate=true;
        if(duplicate)continue;
        for(unsigned j=0;j<recent_count;j++)if(recent_hashes[j]==h){recent=true;break;}
        uint32_t mix=h^(day*0x9e3779b9u);mix^=mix>>16;mix*=0x7feb352du;mix^=mix>>15;mix*=0x846ca68bu;mix^=mix>>16;
        uint64_t score=(recent?(UINT64_C(1)<<32):0)|mix;
        unsigned pos=starts[type];for(unsigned j=pos+1;j<starts[type]+quota[type];j++)if(rank[j]>rank[pos])pos=j;
        if(score<rank[pos]){rank[pos]=score;hashes[pos]=h;items[pos].type=type;strcpy(items[pos].title,title);strcpy(items[pos].reason,reason);}
    }
    bool ok=complete&&!ferror(f);fclose(f);
    for(unsigned i=0;i<count;i++)if(rank[i]==UINT64_MAX)ok=false;
    if(!ok)return false;
    memcpy(next->items,items,sizeof items);next->item_count=count;next->date=today;next->tokens=0;
    for(unsigned i=0;i<count;i++){next->history[next->cursor]=(history_t){today,hashes[i]};next->cursor=(next->cursor+1)%HISTORY;}
    return true;
}
static void run(void *arg){
    (void)arg;
    while(1){
        pet_time_t t;uint32_t today=pet_rtc_read(&t)==ESP_OK?daily_date(&t):0;
        bool online=today&&ready();
        lock();
        bool available=today&&(online||disk.config.mode);
        bool due=today&&daily_due(disk.config.enabled,today,t.hour*60+t.min,disk.config.minute,disk.attempt_date,disk.date);
        if(!available||!disk.config.enabled||(!due&&!manual)){
            if(manual&&!available){manual=false;msg("网络、时钟或 AI 配置不可用");}
            else if(!disk.config.enabled)msg("每日推荐已关闭");
            else if(!available&&due)msg("等待联网、校时与 AI 配置");
            unlock();ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(15000));continue;
        }
        manual=false;
        daily_disk_t *next=malloc(sizeof *next);
        if(!next){msg("内存不足");unlock();ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(60000));continue;}
        *next=disk;next->attempt_date=today;
        bool use_ai=disk.config.mode!=1&&online;
        char *prompt=use_ai?make_prompt(next,today):NULL;
        if(use_ai&&!prompt){free(next);msg("生成参数过长或内存不足");unlock();ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(60000));continue;}
        if(save(next)!=ESP_OK){free(prompt);free(next);msg("无法保存请求记录");unlock();ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(60000));continue;}
        disk.attempt_date=today;busy=true;last_start=esp_timer_get_time();msg(use_ai?"正在生成每日推荐":"正在读取 SD 离线内容");unlock();
        const char *err=NULL;cJSON *response=NULL;bool ok=false,offline=false;
        if(use_ai){
            response=pet_ai_request(false,prompt,&err);free(prompt);
            cJSON *reply=cJSON_GetObjectItemCaseSensitive(response,"reply");
            ok=cJSON_IsString(reply)&&parse(reply->valuestring,next,today);
            cJSON *tokens=cJSON_GetObjectItemCaseSensitive(response,"tokens");
            next->tokens=cJSON_IsNumber(tokens)&&tokens->valuedouble>0&&tokens->valuedouble<=UINT32_MAX?(uint32_t)tokens->valuedouble:0;
        }
        bool backup=false;
        if(!ok&&next->config.mode){
            ok=offline_generate(next,today,DAILY_OFFLINE_PATH);
            if(!ok)backup=ok=offline_generate(next,today,DAILY_OFFLINE_PATH ".bak");
            offline=ok;
        }
        lock();
        if(ok&&save(next)==ESP_OK){disk=*next;msg(backup?"已使用 SD 备用库":offline?"离线内容已更新":"推荐已更新");}
        else if(ok)msg("缓存保存失败，保留原推荐");
        else if(next->config.mode)msg("SD 内容库缺失或所选分类不足，保留原推荐");
        else if(response)msg("格式错误或 30 天内重复，保留原推荐");
        else msg(err?err:"生成失败，保留原推荐");
        busy=false;revision++;unlock();
        cJSON_Delete(response);free(next);
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(15000));
    }
}
static bool disk_valid(const daily_disk_t *d){
    daily_config_t cfg=d->config;cfg.categories &= DAILY_ALLOWED_MASK;if(!cfg.categories)cfg.categories=DAILY_DEFAULT_MASK;
    if(d->magic!=DAILY_MAGIC||!config_valid(&cfg)||d->cursor>=HISTORY||
       (d->date?(d->item_count<1||d->item_count>DAILY_MAX_ITEMS):d->item_count!=0))return false;
    for(unsigned i=0;i<d->item_count;i++)if(d->items[i].type>=DAILY_TYPE_COUNT||
       !valid_text(d->items[i].title,sizeof d->items[i].title,true)||
       !valid_text(d->items[i].reason,sizeof d->items[i].reason,true))return false;
    return true;
}
static bool migrate(const daily_disk_v1_t *v){
    if(v->magic!=LEGACY_MAGIC||v->config.enabled>1||v->config.minute>=1440||
       !valid_text(v->config.preference,sizeof v->config.preference,false)||v->cursor>=LEGACY_HISTORY)return false;
    for(unsigned i=0;i<3&&v->date;i++)if(!valid_text(v->items[i].title,sizeof v->items[i].title,true)||
       !valid_text(v->items[i].reason,sizeof v->items[i].reason,true))return false;
    disk.config.enabled=v->config.enabled;disk.config.minute=v->config.minute;
    memcpy(disk.config.preference,v->config.preference,sizeof disk.config.preference);
    disk.date=v->date;disk.attempt_date=v->attempt_date;disk.tokens=v->tokens;
    disk.item_count=v->date?3:0;
    for(unsigned i=0;i<disk.item_count;i++){
        memcpy(disk.items[i].title,v->items[i].title,sizeof disk.items[i].title);
        memcpy(disk.items[i].reason,v->items[i].reason,sizeof disk.items[i].reason);
        disk.items[i].type=i;
    }
    for(unsigned i=0;i<LEGACY_HISTORY;i++){
        history_t h=v->history[(v->cursor+i)%LEGACY_HISTORY];
        if(h.date&&h.hash)disk.history[disk.cursor++]=h;
    }
    disk.cursor%=HISTORY;return true;
}
esp_err_t pet_daily_start(void){
    mutex=xSemaphoreCreateMutex();if(!mutex)return ESP_ERR_NO_MEM;
    memset(&disk,0,sizeof disk);disk.magic=DAILY_MAGIC;disk.config.enabled=1;disk.config.minute=480;
    disk.config.categories=DAILY_DEFAULT_MASK;disk.config.count=3;
    snprintf(disk.config.preference,sizeof disk.config.preference,"日系、治愈、奇幻、ACG音乐");
    nvs_handle_t h;bool migrated=false;
    if(nvs_open("daily62",NVS_READONLY,&h)==ESP_OK){
        daily_disk_t *saved=malloc(sizeof *saved);size_t size=sizeof *saved;
        esp_err_t e=saved?nvs_get_blob(h,"data4",saved,&size):ESP_ERR_NO_MEM;
        if(e!=ESP_OK&&saved){size=sizeof *saved;e=nvs_get_blob(h,"data3",saved,&size);if(e==ESP_OK&&size==sizeof *saved){saved->config.mode=0;migrated=true;}}
        if(e==ESP_OK&&size==sizeof *saved&&disk_valid(saved)){disk=*saved;if(disk.date)msg("已读取本地缓存");}
        else if(e!=ESP_OK){
            daily_disk_v1_t *old=malloc(sizeof *old);size_t oldsize=sizeof *old;
            if(old&&nvs_get_blob(h,"data",old,&oldsize)==ESP_OK&&oldsize==sizeof *old&&migrate(old)){
                migrated=true;msg("已迁移旧版每日推荐设置及缓存");
            }
            free(old);
        }
        free(saved);nvs_close(h);
    }
    unsigned oldmask=disk.config.categories;
    disk.config.categories &= DAILY_ALLOWED_MASK;
    if(!disk.config.categories)disk.config.categories=DAILY_DEFAULT_MASK;
    unsigned kept=0,oldcount=disk.item_count;
    for(unsigned i=0;i<oldcount;i++)if(DAILY_ALLOWED_MASK&(1u<<disk.items[i].type))disk.items[kept++]=disk.items[i];
    disk.item_count=kept;
    if(!kept)disk.date=0;
    if(oldmask!=disk.config.categories||kept!=oldcount){migrated=true;msg("已移除停用分类及旧缓存");}
    if(migrated)save(&disk); /* keep legacy key intact; retry migration on next boot if not saved */
    return xTaskCreate(run,"daily",8192,NULL,2,&worker)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
