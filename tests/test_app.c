#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "pet_app.c"
static jmp_buf done;
static int tick,home,clock_count,lyric_count;
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out){
    *out=(void*)1;return pdPASS;
}
int ulTaskNotifyTake(int clear,int ticks){
    tick++;
    if(tick==2) pet_app_next_page();
    if(tick==3) pet_app_next_page();
    if(tick==4) pet_app_home();
    if(tick==5) longjmp(done,1);
    return 1;
}
esp_err_t pet_rtc_read(pet_time_t *t){t->sec=tick;t->min=tick==4;return ESP_OK;}
pet_battery_t pet_battery_read(void){return (pet_battery_t){true,3800+tick,70};}
bool pet_net_connected(void){return false;}
bool pet_weather_get(int*a,int*b,int*c){return false;}
uint8_t pet_settings_layout(void){return 0;}
void pet_settings_get(pet_settings_t*s){memset(s,0,sizeof *s);}
uint8_t pet_ui_quote_index(const pet_state_t*s){return 0;}
void pet_ui_draw(const pet_state_t*s,const char*q){home++;}
void pet_ui_draw_lyrics(const pet_state_t*s,lyric_mode_t m,const uint8_t*b){lyric_count++;}
void pet_ui_draw_clock(const pet_state_t*s){clock_count++;}
int main(void){
    assert(pet_app_start()==ESP_OK);
    assert(pet_app_page()==PET_PAGE_HOME);
    pet_app_next_page();assert(pet_app_page()==PET_PAGE_CLOCK);
    pet_app_next_page();assert(pet_app_page()==PET_PAGE_LYRICS);
    pet_app_next_page();assert(pet_app_page()==PET_PAGE_DAILY);
    pet_app_next_page();assert(pet_app_page()==PET_PAGE_HOME);
    pet_app_select(PET_PAGE_LYRICS);assert(pet_app_page()==PET_PAGE_LYRICS);pet_app_home();
    if(!setjmp(done))screen_task(NULL);
    assert(home==2 && clock_count==1 && lyric_count==1);
    pet_state_t state;pet_app_device_state(&state);
    assert(state.time.sec==4 && state.battery.voltage_mv==3804);
    puts("navigation, refresh and snapshot OK");
}
