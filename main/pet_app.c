#include "pet_app.h"
#include "pet_layout.h"
#include "pet_net.h"
#include "pet_settings.h"
#include "pet_weather.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "pet_sdcard.h"
#include "pet_media.h"
#include "pet_health.h"
#include "pet_frame_alloc.h"
#include "pet_office.h"
#include "pet_art.h"
#include "pet_rotation.h"
#include "pet_daily.h"
#include "esp_timer.h"
#include "rlcd.h"
#include <stdio.h>
#include <stdlib.h>
/* Only screen_task owns this union. Switching pages always reloads the
 * appropriate member. Preview frames have entirely separate source bytes. */
typedef union {
    uint8_t portrait[5460];
    uint8_t wallpaper[MEDIA_PHOTO_BYTES];
    uint8_t lyrics[LYRIC_BYTES];
} live_pixels_t;
_Static_assert(sizeof(live_pixels_t)==15000,"400x300 1-bit source buffer");
static bool get_portrait(const media_config_t *cfg,unsigned id,uint8_t *out,bool *missing){
    if(id>2)return false;
    size_t n=media_art_bytes(id);
    if(cfg->portrait[id][0]){
        if(media_read(cfg->portrait[id],out,n))return true;
        if(missing)*missing=true;
    }
    if(art_read(id,out))return true;
    char old[32];snprintf(old,sizeof old,"/ART%u.BIN",id);
    return media_read(old,out,n);
}
#endif
static SemaphoreHandle_t lock;
static pet_state_t snapshot;
static pet_page_t current;
static TaskHandle_t display;
#ifdef ESP_PLATFORM
static SemaphoreHandle_t render_lock;
static uint8_t screen_frame[RLCD_WIDTH*RLCD_HEIGHT/8];
static bool frame_ready;
static uint64_t page_since;
static uint64_t media_now(void){return (uint64_t)esp_timer_get_time()/1000000;}
static void set_page_locked(pet_page_t p,uint64_t now){current=p;page_since=now;}
void pet_app_media_changed(void){
    media_nav_t n;media_nav_get(&n);
    xSemaphoreTake(lock,portMAX_DELAY);
    if(!media_has(&n,current))set_page_locked(n.boot,media_now());
    else page_since=media_now();
    xSemaphoreGive(lock);xTaskNotifyGive(display);
}
static void capture_frame(void){
    xSemaphoreTake(lock,portMAX_DELAY);
    frame_ready=rlcd_copy_panel_frame(screen_frame,sizeof screen_frame);
    xSemaphoreGive(lock);
}
bool pet_app_frame_ready(void) {
    if(!lock)return false;
    xSemaphoreTake(lock,portMAX_DELAY);
    bool ready=frame_ready;
    xSemaphoreGive(lock);
    return ready;
}
bool pet_app_screen_frame(uint8_t *out,size_t n){
    if(!out||n!=sizeof screen_frame)return false;
    xSemaphoreTake(lock,portMAX_DELAY);
    bool ok=frame_ready;
    if(ok)memcpy(out,screen_frame,n);
    xSemaphoreGive(lock);
    return ok;
}
/* Candidate snapshot uses the same C page renderer as the panel. The render
 * mutex prevents offscreen primitives from interleaving with live drawing.
 * Actual framebuffer remains untouched even if LCD SPI/DMA is finishing. */
static bool preview_frame(pet_page_t page,int layout,uint8_t *out,size_t n){
    if(!out||n!=sizeof screen_frame||(unsigned)page>=PET_PAGE_COUNT||!render_lock)return false;
    /* Use a private source buffer. Do not mutate the live SD portrait cache. */
    pet_state_t state;
    xSemaphoreTake(lock,portMAX_DELAY);
    state=snapshot;
    bool ready=frame_ready;
    xSemaphoreGive(lock);
    if(!ready)return false;
    if(layout>=0)state.layout=(uint8_t)layout;
    bool portrait=page==PET_PAGE_HOME && state.layout!=PET_HOME_COVER;
    bool background=page==PET_PAGE_HOME && !portrait && state.overlay;
    size_t scratch_size=background?MEDIA_PHOTO_BYTES:portrait?5460:page==PET_PAGE_LYRICS?LYRIC_BYTES:page==PET_PAGE_WALLPAPER?MEDIA_PHOTO_BYTES:0;
    uint8_t *scratch=pet_frame_alloc(scratch_size);
    if(scratch_size&&!scratch)return false;
    bool found=false;
    /* No SD reads while holding the live renderer mutex. */
    if(portrait || background || page==PET_PAGE_WALLPAPER){
        media_config_t cfg;
        media_get(&cfg);
        if(background)state.art=media_read(cfg.wallpaper,scratch,MEDIA_PHOTO_BYTES)?scratch:NULL;
        else if(portrait)
            state.art=get_portrait(&cfg,pet_home_art_slot(state.layout),scratch,NULL)?scratch:NULL;
        else found=media_read(cfg.wallpaper,scratch,MEDIA_PHOTO_BYTES);
    }
    if(xSemaphoreTake(render_lock,pdMS_TO_TICKS(2500))!=pdTRUE){free(scratch);return false;}
    bool ok=rlcd_preview_begin(out,n);
    if(ok){
        if(page==PET_PAGE_CLOCK)pet_ui_draw_clock(&state);
        else if(page==PET_PAGE_DAILY){
            daily_view_t daily;pet_daily_get(&daily);pet_ui_draw_daily(&state,&daily);
        }else if(page==PET_PAGE_LYRICS){
            lyric_mode_t mode=pet_lyrics_get(scratch,NULL);
            pet_ui_draw_lyrics(&state,mode,scratch);
        }else if(page==PET_PAGE_WALLPAPER){
            pet_ui_draw_wallpaper(found?scratch:NULL);
        }else if(page>=PET_PAGE_WORK){
            office_view_t v;office_get(&v);pet_ui_draw_office(page,&state,&v);
        }else{
            pet_ui_draw(&state,NULL);
        }
        rlcd_preview_end();
    }
    xSemaphoreGive(render_lock);
    free(scratch);return ok;
}

bool pet_app_preview_frame(pet_page_t page,uint8_t *out,size_t n){return preview_frame(page,-1,out,n);}
bool pet_app_preview_layout(unsigned layout,uint8_t *out,size_t n){return layout<PET_HOME_LAYOUTS&&preview_frame(PET_PAGE_HOME,(int)layout,out,n);}

bool pet_app_preview_resource(unsigned slot,const char *path,uint8_t *out,size_t n){
    if(slot>3||!out||n!=sizeof screen_frame||!render_lock)return false;
    size_t size=slot==3?MEDIA_PHOTO_BYTES:media_art_bytes(slot);
    uint8_t *bits=pet_frame_alloc(size);if(!bits)return false;
    if(!media_read(path,bits,size)){free(bits);return false;}
    if(xSemaphoreTake(render_lock,pdMS_TO_TICKS(2500))!=pdTRUE){free(bits);return false;}
    pet_state_t state;
    xSemaphoreTake(lock,portMAX_DELAY);state=snapshot;bool ready=frame_ready;xSemaphoreGive(lock);
    bool ok=ready&&rlcd_preview_begin(out,n);
    if(ok){
        if(slot==3)pet_ui_draw_wallpaper(bits);
        else{state.layout=slot;state.art=bits;pet_ui_draw(&state,NULL);}
        rlcd_preview_end();
    }
    xSemaphoreGive(render_lock);free(bits);return ok;
}

#endif
static void change_page(bool home) {
#ifdef ESP_PLATFORM
    media_nav_t n;media_nav_get(&n);
#endif
    xSemaphoreTake(lock,portMAX_DELAY);
#ifdef ESP_PLATFORM
    set_page_locked(home?(media_has(&n,PET_PAGE_HOME)?PET_PAGE_HOME:n.boot):media_next(&n,current),media_now());
#else
    current=home?PET_PAGE_HOME:(pet_page_t)((current+1)%PET_PAGE_WALLPAPER);
#endif
    xSemaphoreGive(lock);
    xTaskNotifyGive(display);
}
void pet_app_next_page(void) { change_page(false); }
void pet_app_home(void) { change_page(true); }
bool pet_app_select(pet_page_t page){
    if((unsigned)page>=PET_PAGE_COUNT)return false;
#ifdef ESP_PLATFORM
    media_nav_t n;media_nav_get(&n);
    if(!media_has(&n,page))return false;
#endif
    xSemaphoreTake(lock,portMAX_DELAY);
#ifdef ESP_PLATFORM
    if(current!=page)set_page_locked(page,media_now());
    else page_since=media_now();
#else
    current=page;
#endif
    xSemaphoreGive(lock);
    xTaskNotifyGive(display);
    return true;
}
pet_page_t pet_app_page(void) {
    xSemaphoreTake(lock,portMAX_DELAY);
    pet_page_t p=current;
    xSemaphoreGive(lock);
    return p;
}
void pet_app_device_state(pet_state_t *out) {
    if (!out) return;
    xSemaphoreTake(lock,portMAX_DELAY);
    *out=snapshot;
    xSemaphoreGive(lock);
}
static bool changed(const pet_state_t *a,const pet_state_t *b,pet_page_t page) {
    if (a->time_valid!=b->time_valid || a->time.year!=b->time.year ||
        a->time.mon!=b->time.mon || a->time.day!=b->time.day ||
        a->time.hour!=b->time.hour || a->time.min!=b->time.min) return true;
    if (page==PET_PAGE_CLOCK) return a->battery.valid!=b->battery.valid || a->battery.percent!=b->battery.percent || a->wifi_connected!=b->wifi_connected || a->show_weather!=b->show_weather || a->weather_valid!=b->weather_valid || a->temp_c!=b->temp_c || a->humidity_pct!=b->humidity_pct || a->wmo!=b->wmo;
    if (page==PET_PAGE_LYRICS) return a->battery.valid!=b->battery.valid || a->battery.percent!=b->battery.percent || a->wifi_connected!=b->wifi_connected;
    return memcmp(a->tiles,b->tiles,sizeof a->tiles)!=0 || a->overlay!=b->overlay || a->clock_hide!=b->clock_hide || (a->layout==PET_HOME_COVER && strcmp(a->character_name,b->character_name)!=0) || a->layout!=b->layout || a->battery.valid!=b->battery.valid || a->battery.percent!=b->battery.percent ||
        a->wifi_connected!=b->wifi_connected || a->show_weather!=b->show_weather ||
        a->weather_valid!=b->weather_valid || a->temp_c!=b->temp_c ||
        a->humidity_pct!=b->humidity_pct || a->wmo!=b->wmo;
}
static void screen_task(void *arg) {
    (void)arg;
    pet_settings_t settings;
#ifdef ESP_PLATFORM
    static live_pixels_t pixels;
    uint64_t retry_at=0;
    static media_config_t cfg;
    uint32_t media_seen=0,photo_media_seen=0;
    bool photo_valid=false;
    static office_view_t office;
    uint32_t office_seen=0;bool office_fresh=false;
    uint32_t seen=0;
    uint64_t battery_next=0;
    pet_battery_t cached_battery={0};
    static daily_view_t daily;
    uint32_t last_daily=0;
#endif
    pet_page_t previous=PET_PAGE_COUNT;
    pet_state_t last={0};
#ifdef ESP_PLATFORM
    lyric_mode_t last_mode=LYRIC_WAITING;
    uint32_t last_revision=0;
#endif
    for (;;) {
        pet_state_t state={0};
        state.time_valid=pet_rtc_read(&state.time)==ESP_OK;
        #ifdef ESP_PLATFORM
        uint64_t now_s=esp_timer_get_time()/1000000;
        if(now_s>=battery_next){cached_battery=pet_battery_read();battery_next=now_s+30;}
        state.battery=cached_battery;
#else
        state.battery=pet_battery_read();
#endif
        state.wifi_connected=pet_net_connected();
        pet_settings_get(&settings);
        state.layout=pet_settings_layout();
        _Static_assert(sizeof state.character_name==sizeof settings.character_name,"name capacity");
        memcpy(state.character_name,settings.character_name,sizeof state.character_name);
        #ifdef ESP_PLATFORM
        uint32_t extra=pet_extra_display();
        pet_tiles_get(state.tiles);state.clock_hide=(extra>>1)&7;state.overlay=extra>>4;
        state.layout=rotation_layout(state.layout,extra&1,now_s);

#endif
        state.show_weather=settings.show_weather!=0;
        if (state.show_weather)
            state.weather_valid=pet_weather_get(&state.temp_c,&state.humidity_pct,&state.wmo);
#ifdef ESP_PLATFORM
        uint32_t mrev=media_revision();
        media_get(&cfg);
#endif
        xSemaphoreTake(lock,portMAX_DELAY);
#ifdef ESP_PLATFORM
        if(media_revision()!=mrev){xSemaphoreGive(lock);continue;}
#endif
        snapshot=state;
#ifdef ESP_PLATFORM
        if(!media_has(&cfg.nav,current))set_page_locked(cfg.nav.boot,now_s);
        if(cfg.nav.seconds&&cfg.nav.count>1&&now_s>=page_since&&now_s-page_since>=cfg.nav.seconds)
            set_page_locked(media_next(&cfg.nav,current),now_s);
#endif
        pet_page_t page=current;
        xSemaphoreGive(lock);
        bool updated=false;
#ifdef ESP_PLATFORM
        uint32_t revision=art_revision();
        updated=revision!=seen || mrev!=media_seen;

#endif

        state.time.sec=0;
        state.battery.voltage_mv=0;
#ifdef ESP_PLATFORM
        if(previous!=page)retry_at=0;
        if(page!=PET_PAGE_HOME)updated=false;
        if(page==PET_PAGE_HOME) {
            if(updated || previous!=page || last.layout!=state.layout || last.overlay!=state.overlay || (retry_at && now_s>=retry_at)){
                bool missing=false;
                if(state.layout==PET_HOME_COVER && state.overlay){
                    bool loaded=cfg.wallpaper[0] && media_read(cfg.wallpaper,pixels.wallpaper,MEDIA_PHOTO_BYTES);
                    state.art=loaded?pixels.wallpaper:NULL;
                    missing=cfg.wallpaper[0]&&!loaded;
                }else state.art=state.layout!=PET_HOME_COVER && get_portrait(&cfg,pet_home_art_slot(state.layout),pixels.portrait,&missing)
                          ?pixels.portrait:NULL;
                if(missing)pet_health_resource_miss();
                retry_at=missing?now_s+30:0;
                updated=true;
            } else state.art=last.art;
        }
        if(page==PET_PAGE_WALLPAPER){
            updated=previous!=page||mrev!=photo_media_seen||(retry_at&&now_s>=retry_at);
            if(updated){
                photo_valid=media_read(cfg.wallpaper,pixels.wallpaper,sizeof pixels.wallpaper);
                bool missing=cfg.wallpaper[0]&&!photo_valid;
                if(missing)pet_health_resource_miss();
                retry_at=missing?now_s+30:0;
                photo_media_seen=mrev;
            }
        }
        if(page>=PET_PAGE_WORK){
            office_get(&office);
            updated=office.revision!=office_seen||office.fresh!=office_fresh;
        }
        lyric_mode_t mode=LYRIC_WAITING;
        uint32_t lyric_revision=0;
        if(page==PET_PAGE_DAILY){pet_daily_get(&daily);updated=daily.revision!=last_daily;}
        if(page==PET_PAGE_LYRICS){
            mode=pet_lyrics_get(pixels.lyrics,&lyric_revision);
            updated=mode!=last_mode || (mode!=LYRIC_WAITING && lyric_revision!=last_revision);
        }
#endif
        if (updated || previous!=page || (page!=PET_PAGE_WALLPAPER&&changed(&last,&state,page))) {
#ifdef ESP_PLATFORM
            xSemaphoreTake(render_lock,portMAX_DELAY);
#endif
            if (page==PET_PAGE_CLOCK) pet_ui_draw_clock(&state);
#ifdef ESP_PLATFORM
            else if(page==PET_PAGE_DAILY){pet_ui_draw_daily(&state,&daily);last_daily=daily.revision;}
            else if(page==PET_PAGE_WALLPAPER)pet_ui_draw_wallpaper(photo_valid?pixels.wallpaper:NULL);
            else if(page>=PET_PAGE_WORK){pet_ui_draw_office(page,&state,&office);office_seen=office.revision;office_fresh=office.fresh;}
#endif
            else if(page==PET_PAGE_LYRICS){
#ifdef ESP_PLATFORM
                pet_ui_draw_lyrics(&state,mode,pixels.lyrics);
                last_mode=mode;last_revision=lyric_revision;
#else
                pet_ui_draw_lyrics(&state,LYRIC_WAITING,NULL);
#endif
            }
            else {
#ifdef ESP_PLATFORM
                seen=revision;media_seen=mrev;
#endif
                pet_ui_draw(&state,NULL);
            }
#ifdef ESP_PLATFORM
            capture_frame();
            xSemaphoreGive(render_lock);
#endif
            previous=page;
            last=state;

        }
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1000));
    }
}
esp_err_t pet_app_start(void) {
    lock=xSemaphoreCreateMutex();
    if (!lock) return ESP_ERR_NO_MEM;
#ifdef ESP_PLATFORM
    render_lock=xSemaphoreCreateMutex();
    if(!render_lock)return ESP_ERR_NO_MEM;
    media_nav_t n;media_nav_get(&n);set_page_locked(n.boot,media_now());
#endif
    return xTaskCreate(screen_task,"screen",8192,NULL,2,&display)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
