#include "pet_lyrics.h"
#include <string.h>
void lyrics_accept(lyric_frame_t *f,lyric_mode_t mode,const uint8_t *bits,uint64_t now){
    if(mode!=f->mode || (bits && memcmp(f->bits,bits,LYRIC_BYTES))){
        if(bits)memcpy(f->bits,bits,LYRIC_BYTES);
        f->mode=mode;
        f->revision++;
    }
    f->seen_ms=now;
}
lyric_mode_t lyrics_mode(const lyric_frame_t *f,uint64_t now){
    return now-f->seen_ms>=LYRIC_TTL_MS?LYRIC_WAITING:f->mode;
}
const char *lyrics_source_name(lyric_source_t source){
    switch(source){
        case LYRIC_WINDOWS:return "windows";
        case LYRIC_ANDROID:return "android";
        case LYRIC_WEB:return "web";
        case LYRIC_LEGACY:return "legacy";
        default:return "auto";
    }
}
bool lyrics_source_parse(const char *name,lyric_source_t *source){
    if(!name||!source)return false;
    for(unsigned i=0;i<=LYRIC_LEGACY;i++){
        if(!strcmp(name,lyrics_source_name((lyric_source_t)i))){*source=(lyric_source_t)i;return true;}
    }
    return false;
}
bool lyrics_client_valid(lyric_source_t source,const char *id){
    if(source==LYRIC_LEGACY)return id && !strcmp(id,"legacy");
    if(source<LYRIC_WINDOWS||source>LYRIC_WEB||!id||strlen(id)!=LYRIC_CLIENT_LEN)return false;
    for(const char *p=id;*p;p++)if(!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')))return false;
    return true;
}
lyric_source_t lyrics_owner(const lyric_bus_t *bus,uint64_t now){
    return lyrics_mode(&bus->frame,now)==LYRIC_WAITING?LYRIC_AUTO:bus->owner;
}
bool lyrics_submit(lyric_bus_t *bus,lyric_source_t source,const char *id,lyric_mode_t mode,const uint8_t *bits,uint64_t now){
    if(!lyrics_client_valid(source,id)||mode>LYRIC_PAUSED||mode<LYRIC_WAITING)return false;
    lyric_source_t active=lyrics_owner(bus,now);
    if(active!=LYRIC_AUTO&&(active!=source||strcmp(bus->client,id)))return false;
    if(mode==LYRIC_WAITING){
        if(active!=LYRIC_AUTO){
            lyrics_accept(&bus->frame,LYRIC_WAITING,NULL,now);
            bus->owner=LYRIC_AUTO;bus->client[0]=0;
        }
        return true;
    }
    if(!bits||(bus->policy!=LYRIC_AUTO&&bus->policy!=source))return false;
    bus->owner=source;strcpy(bus->client,id);
    lyrics_accept(&bus->frame,mode,bits,now);
    return true;
}
bool lyrics_select(lyric_bus_t *bus,lyric_source_t policy,uint64_t now){
    if(policy<LYRIC_AUTO||policy>LYRIC_WEB)return false;
    bus->policy=policy;bus->owner=LYRIC_AUTO;bus->client[0]=0;
    lyrics_accept(&bus->frame,LYRIC_WAITING,NULL,now);
    return true;
}
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_err.h"
static lyric_bus_t bus;
static SemaphoreHandle_t mutex;
void pet_lyrics_init(void){mutex=xSemaphoreCreateMutex();ESP_ERROR_CHECK(mutex?ESP_OK:ESP_ERR_NO_MEM);}
bool pet_lyrics_set(lyric_source_t source,const char *id,lyric_mode_t mode,const uint8_t *bits){
    xSemaphoreTake(mutex,portMAX_DELAY);
    bool ok=lyrics_submit(&bus,source,id,mode,bits,esp_timer_get_time()/1000);
    xSemaphoreGive(mutex);return ok;
}
bool pet_lyrics_select(lyric_source_t policy){
    xSemaphoreTake(mutex,portMAX_DELAY);
    bool ok=lyrics_select(&bus,policy,esp_timer_get_time()/1000);
    xSemaphoreGive(mutex);return ok;
}
void pet_lyrics_sources(lyric_source_t *policy,lyric_source_t *owner){
    xSemaphoreTake(mutex,portMAX_DELAY);
    if(policy)*policy=bus.policy;
    if(owner)*owner=lyrics_owner(&bus,esp_timer_get_time()/1000);
    xSemaphoreGive(mutex);
}
lyric_mode_t pet_lyrics_get(uint8_t *out,uint32_t *revision){
    xSemaphoreTake(mutex,portMAX_DELAY);
    lyric_mode_t mode=lyrics_mode(&bus.frame,esp_timer_get_time()/1000);
    if(out && mode!=LYRIC_WAITING)memcpy(out,bus.frame.bits,LYRIC_BYTES);
    if(revision)*revision=bus.frame.revision;
    xSemaphoreGive(mutex);
    return mode;
}
#endif
