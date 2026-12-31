/* Host test of ESP_PLATFORM app path + actual RLCD primitives/UI.
 * No physical panel calls are needed. Both framebuffers must stay isolated. */
#define ESP_PLATFORM 1
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rlcd.c"
#include "pet_ui.c"
#include "pet_app.c"
#include "nvs.h"
static jmp_buf stop;
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out){*out=(void*)1;return pdPASS;}
static void (*after_draw)(void);
int ulTaskNotifyTake(int clear,int ticks){
    if(after_draw){after_draw();return 0;}
    longjmp(stop,1);return 0;
}
static uint64_t fake_seconds=1;
int64_t esp_timer_get_time(void){return fake_seconds*1000000;}
esp_err_t pet_rtc_read(pet_time_t *t){*t=(pet_time_t){.year=26,.mon=12,.day=23,.hour=8,.min=0};return ESP_OK;}
pet_battery_t pet_battery_read(void){return(pet_battery_t){true,3800,97};}
bool pet_net_connected(void){return true;}
bool pet_weather_get(int*a,int*b,int*c){*a=12;*b=45;*c=0;return true;}
static uint8_t active_theme;
uint8_t pet_settings_layout(void){return active_theme;}
static unsigned extra_flags;
void pet_tiles_get(uint32_t out[3]){out[0]=out[1]=out[2]=0;}
uint32_t pet_extra_display(void){return extra_flags;}
void pet_settings_get(pet_settings_t *s){memset(s,0,sizeof *s);}
static unsigned resource_misses;
void pet_health_resource_miss(void){resource_misses++;}
bool pet_sdcard_available(void){return true;}
uint32_t art_revision(void){return 1;}
static unsigned read_calls;
bool art_read(unsigned id,uint8_t *out){read_calls++;memset(out,0x55,id==2?4512:5460);return true;}
lyric_mode_t pet_lyrics_get(uint8_t *out,uint32_t *revision){if(out)memset(out,0x55,LYRIC_BYTES);if(revision)*revision=1;return LYRIC_PLAYING;}
void pet_daily_get(daily_view_t *out){*out=(daily_view_t){.config={.enabled=1},.date=20261223,.item_count=3,.items={{"葬送的芙莉莲","温柔奇幻",DAILY_ANIME},{"花譜","ヨルシカ",DAILY_MUSIC},{"义妹生活","日常细腻",DAILY_MOVIE}},.revision=1};}
static media_config_t persisted;
static bool stored;
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *out,size_t *n){if(!stored||*n<sizeof persisted)return ESP_FAIL;memcpy(out,&persisted,sizeof persisted);*n=sizeof persisted;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *in,size_t n){if(n!=sizeof persisted)return ESP_FAIL;memcpy(&persisted,in,n);stored=true;return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){return ESP_OK;}
void nvs_close(nvs_handle_t h){}
static int stage;
static uint8_t fallback[15000],restored[15000];
static void repeat_page(void){
    if(stage==0){
        assert(pet_app_frame_ready());
        assert(resource_misses==1);
        assert(pet_app_screen_frame(fallback,sizeof fallback));
        fake_seconds+=29;
    }else if(stage==1){
        assert(resource_misses==1);
        FILE *f=fopen(PET_SD_PREFIX "/restored.bin","wb");assert(f);
        for(int i=0;i<15000;i++)fputc(0xa5,f);
        assert(!fclose(f));
        fake_seconds++;
    }else if(stage==2){
        assert(resource_misses==1);
        assert(pet_app_screen_frame(restored,15000));
        assert(memcmp(restored,fallback,15000));
        assert(pet_app_select(PET_PAGE_LYRICS));
    }else if(stage==3){
        assert(memcmp(restored,s_fb,15000));
        assert(pet_app_select(PET_PAGE_HOME));
    }else if(stage==4){
        assert(memcmp(restored,s_fb,15000));
        assert(pet_app_select(PET_PAGE_WALLPAPER));
    }else{
        assert(!memcmp(restored,s_fb,15000));
        after_draw=NULL;longjmp(stop,1);
    }
    stage++;
}
int main(void){
    s_fb_len=15000;s_fb=malloc(s_fb_len);assert(s_fb);
    assert(media_init()==ESP_OK);
    assert(office_init()==ESP_OK);
    assert(pet_app_start()==ESP_OK);
    assert(!pet_app_select(PET_PAGE_WALLPAPER)); // default upgrade preserves 4 pages
    static media_config_t c;media_get(&c);c.nav.order[c.nav.count++]=PET_PAGE_WALLPAPER;
    strcpy(c.wallpaper,"/photo1.bin");
    assert(media_save(&c)==ESP_OK);pet_app_media_changed();
    static uint8_t actual[15000],candidate[15000],after[15000],candidates[PET_PAGE_COUNT][15000];
    assert(!pet_app_preview_frame(PET_PAGE_HOME,candidate,sizeof candidate)); // pre-first-frame
    if(!setjmp(stop))screen_task(NULL);
    assert(pet_app_page()==PET_PAGE_HOME);
    assert(pet_app_screen_frame(actual,sizeof actual));
    assert(!pet_app_preview_frame(PET_PAGE_COUNT,candidate,sizeof candidate));
    assert(!pet_app_preview_frame(PET_PAGE_HOME,candidate,sizeof candidate-1));
    for(unsigned i=0;i<PET_PAGE_COUNT;i++){
        assert(pet_app_preview_frame(i,candidates[i],15000));
        assert(pet_app_page()==PET_PAGE_HOME);
        assert(pet_app_screen_frame(after,sizeof after));
        assert(!memcmp(after,actual,15000));
        assert(!memcmp(s_fb,actual,15000));
        assert(!s_preview_fb);
    }
    for(unsigned theme=0;theme<PET_HOME_LAYOUTS;theme++){
        unsigned reads=read_calls;
        assert(pet_app_preview_layout(theme,candidate,15000));
        if(theme==PET_HOME_COVER)assert(read_calls==reads);
        assert(pet_app_page()==PET_PAGE_HOME&&!memcmp(s_fb,actual,15000));
        if(theme)assert(memcmp(candidate,actual,15000));
    }
    assert(!pet_app_preview_layout(7,candidate,15000));
    unsigned reads=read_calls;
    active_theme=PET_HOME_COVER;
    if(!setjmp(stop))screen_task(NULL);
    assert(pet_app_screen_frame(after,15000)&&!memcmp(after,candidate,15000));
    assert(read_calls==reads);
    static uint8_t plain[15000];
    memcpy(plain,after,15000);
    for(unsigned j=1;j<=8;j++){
        extra_flags=j<<4;
        if(!setjmp(stop))screen_task(NULL);
        assert(pet_app_screen_frame(after,15000)&&memcmp(after,plain,15000));
        assert(pet_app_preview_layout(6,candidate,15000)&&!memcmp(after,candidate,15000));
    }
    extra_flags=0;
    active_theme=0;
    if(!setjmp(stop))screen_task(NULL);
    assert(pet_app_screen_frame(after,15000)&&!memcmp(after,actual,15000));
    assert(!memcmp(candidates[PET_PAGE_HOME],actual,15000));
    for(unsigned i=1;i<PET_PAGE_COUNT;i++)assert(memcmp(candidates[i],actual,15000));
    // After an explicit apply, draw and capture the selected page.
    for(unsigned i=1;i<PET_PAGE_COUNT;i++){
        pet_app_select(i);
        if(!setjmp(stop))screen_task(NULL);
        assert(pet_app_screen_frame(after,15000));
        assert(!memcmp(candidates[i],after,15000));
    }
    // Telemetry validation, availability and expiry.
    office_metrics_t m={.cpu=34,.ram=50,.disk=70,.rx=42,.tx=11,.gateway_ms=1,.gateway_loss=0,.server_ms=-1,.server_loss=-1,.dns=1};
    assert(office_push(&m));office_view_t ov;office_get(&ov);assert(ov.fresh&&ov.metrics.cpu==34);
    m.cpu=101;assert(!office_push(&m));fake_seconds+=46;office_get(&ov);assert(!ov.fresh);
    assert(pet_app_select(PET_PAGE_WALLPAPER));if(!setjmp(stop))screen_task(NULL);
    assert(pet_app_screen_frame(after,15000));
    // Resource candidate preview does not write the physical screen.
    assert(pet_app_preview_resource(3,"/photo2.bin",candidate,15000));
    assert(memcmp(candidate,after,15000)&&!memcmp(s_fb,after,15000));
    assert(pet_app_preview_resource(0,"/artA.bin",candidate,15000));
    assert(!memcmp(s_fb,after,15000));
    // Test persisted navigation, disabled pages, default page fallback and manual order.
    media_get(&c);c.nav.count=2;c.nav.order[0]=PET_PAGE_CLOCK;c.nav.order[1]=PET_PAGE_WALLPAPER;c.nav.boot=PET_PAGE_CLOCK;
    c.nav.seconds=10;assert(media_save(&c)==ESP_OK);pet_app_media_changed();assert(!pet_app_select(PET_PAGE_LYRICS));
    pet_app_home();assert(pet_app_page()==PET_PAGE_CLOCK);pet_app_next_page();assert(pet_app_page()==PET_PAGE_WALLPAPER);pet_app_next_page();assert(pet_app_page()==PET_PAGE_CLOCK);
    fake_seconds+=10;if(!setjmp(stop))screen_task(NULL);assert(pet_app_page()==PET_PAGE_WALLPAPER);
    assert(media_init()==ESP_OK);media_get(&c);assert(c.nav.count==2&&c.nav.boot==PET_PAGE_CLOCK);
    persisted.nav.count=3;persisted.nav.order[0]=PET_PAGE_CLOCK;persisted.nav.order[1]=8;persisted.nav.order[2]=PET_PAGE_WALLPAPER;persisted.nav.boot=8;
    assert(media_init()==ESP_OK);media_get(&c);assert(c.nav.count==2&&c.nav.boot==PET_PAGE_CLOCK&&!media_has(&c.nav,8));
    c.nav.order[1]=PET_PAGE_CLOCK;assert(!media_valid(&c));
    media_defaults(&c);c.nav.order[c.nav.count++]=PET_PAGE_WALLPAPER;
    strcpy(c.wallpaper,"/restored.bin");assert(media_save(&c)==ESP_OK);
    assert(pet_app_select(PET_PAGE_WALLPAPER));
    resource_misses=0;after_draw=repeat_page;
    if(!setjmp(stop))screen_task(NULL);
    assert(stage==5&&resource_misses==1);
    puts("P9.8 live union: 15000 bytes, fallback and 30s recovery, wallpaper -> lyrics -> home -> wallpaper OK");
    free(s_fb);puts("P6.8 C candidate rendering: eight pages, unchanged live frame, application parity, static SD wallpaper, telemetry TTL, manual/auto page rotation, persistent navigation, hide and fallback OK");
}
