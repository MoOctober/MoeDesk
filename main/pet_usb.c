#include "pet_usb.h"
#include "pet_usb_wire.h"
#include "pet_health.h"
#include <inttypes.h>
#include "pet_settings.h"
#include "pet_lyrics.h"
#include "pet_office.h"
#include "pet_app.h"
#include "pet_config.h"
#include "pet_clock_input.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
static usb_wire_t parser;
static void reply(const uint8_t *id,unsigned code,const char *json){
    uint8_t payload[300],h[10];size_t n=strlen(json);
    if(n>sizeof payload-6)return;
    memcpy(payload,id,4);payload[4]=code&255;payload[5]=code>>8;memcpy(payload+6,json,n);
    usb_wire_header(h,"MR8!",payload,n+6);
    if(usb_serial_jtag_write_bytes(h,sizeof h,pdMS_TO_TICKS(100))!=sizeof h)return;
    usb_serial_jtag_write_bytes(payload,n+6,pdMS_TO_TICKS(100));
}
static void dispatch(const uint8_t *p,size_t n){
    unsigned op=p[4],pwlen=p[5],code=400;
    if(pwlen<4||pwlen>32||n<38+pwlen){reply(p,400,"{}");return;}
    char pw[33],client[33];memcpy(client,p+6,32);client[32]=0;
    memcpy(pw,p+38,pwlen);pw[pwlen]=0;
    if(strlen(pw)!=pwlen||!pet_settings_password_is_set()||!pet_settings_password_ok(pw)){
        memset(pw,0,sizeof pw);reply(p,401,"{}");return;
    }
    memset(pw,0,sizeof pw);
    if(!lyrics_client_valid(LYRIC_WINDOWS,client)){reply(p,400,"{}");return;}
    const uint8_t *b=p+38+pwlen;size_t len=n-38-pwlen;
    if(op==1&&len==0){
        lyric_source_t policy,owner;pet_lyrics_sources(&policy,&owner);
        /* op 1 remains backwards compatible. The response budget is 294
         * JSON bytes after nonce and status. Never transmit truncated JSON. */
        char json[295];
        pet_health_t h;
        pet_health_read(&h);
        int used=snprintf(json,sizeof json,
            "{\"device\":{\"version\":\"%s\"},\"lyrics_policy\":\"%s\",\"lyrics_source\":\"%s\",\"transport\":\"usb\","
            "\"health\":{\"boot\":%" PRIu32 ",\"up\":%" PRIu32 ",\"free\":%" PRIu32
            ",\"low\":%" PRIu32 ",\"largest\":%" PRIu32 ",\"sd\":%" PRIu32
            ",\"io\":%" PRIu32 ",\"miss\":%" PRIu32 ",\"wr\":%" PRIu32 "}}",
            MOEDESK_VERSION,lyrics_source_name(policy),lyrics_source_name(owner),
            h.boot,h.up,h.free,h.low,h.largest,h.sd,h.io,h.miss,h.wr);
        if(used<0 || (size_t)used>=sizeof json){reply(p,500,"{}");return;}
        reply(p,200,json);return;
    }
    if(op==2&&len==LYRIC_BYTES+1&&(b[0]==1||b[0]==2))
        code=pet_lyrics_set(LYRIC_WINDOWS,client,b[0]==1?LYRIC_PLAYING:LYRIC_PAUSED,b+1)?200:409;
    else if(op==3&&len==0)code=pet_lyrics_set(LYRIC_WINDOWS,client,LYRIC_WAITING,NULL)?200:409;
    else if(op==4&&len==0)code=pet_lyrics_select(LYRIC_WINDOWS)?200:400;
    else if(op==5&&len==1&&b[0]<PET_PAGE_COUNT)code=pet_app_select((pet_page_t)b[0])?200:409;
    else if(op==6&&len==40){
        int a[10];bool ok=true;
        for(int i=0;i<10;i++){uint32_t v=usb_u32(b+i*4);if(v==UINT32_MAX)a[i]=-1;else if(v<=10000000)a[i]=(int)v;else{ok=false;break;}}
        if(ok){office_metrics_t m={a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8],a[9]};code=office_push(&m)?200:400;}
    }
    else if(op==7&&len==6&&pet_clock_valid(2000u+b[0],b[1],b[2],b[3],b[4],b[5]))
        code=pet_rtc_set(b[0],b[1],b[2],b[3],b[4],b[5])==ESP_OK?200:500;
    reply(p,code,code==200?"{\"ok\":true}":"{}");
}
static void usb_task(void *arg){
    (void)arg;uint8_t chunk[512];unsigned idle=0;
    while(1){
        int n=usb_serial_jtag_read_bytes(chunk,sizeof chunk,pdMS_TO_TICKS(100));
        if(n<=0){if(++idle>=10){usb_wire_reset(&parser);idle=0;}continue;}
        idle=0;
        for(int i=0;i<n;i++)if(usb_wire_byte(&parser,chunk[i])){
            dispatch(parser.data,parser.length);memset(parser.data,0,parser.length);usb_wire_reset(&parser);
        }
    }
}
esp_err_t pet_usb_start(void){
    usb_serial_jtag_driver_config_t cfg={.rx_buffer_size=2048,.tx_buffer_size=1024};
    esp_err_t e=usb_serial_jtag_driver_install(&cfg);if(e!=ESP_OK)return e;
    if(xTaskCreate(usb_task,"moedesk_usb",6144,NULL,4,NULL)!=pdPASS){usb_serial_jtag_driver_uninstall();return ESP_ERR_NO_MEM;}
    return ESP_OK;
}
