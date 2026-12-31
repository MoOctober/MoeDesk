#include "pet_media.h"
#include "nvs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static bool mounted=true;
bool pet_sdcard_available(void){return mounted;}
esp_err_t nvs_open(const char *s,int m,nvs_handle_t *h){return ESP_FAIL;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *k,const void *b,size_t n){return ESP_FAIL;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *k,void *b,size_t *n){return ESP_FAIL;}
esp_err_t nvs_commit(nvs_handle_t h){return ESP_FAIL;}
void nvs_close(nvs_handle_t h){}
int main(void){
    static uint8_t data[MEDIA_PHOTO_BYTES];
    assert(!media_read("/missing.bin",data,5460));
    assert(!media_read("/ART1.BIN",data,5460));
    assert(!media_read("/ART2.BIN",data,4512));
    assert(media_file_valid("/ART0.BIN",5460));
    assert(media_read("/ART0.BIN",data,5460)&&data[0]==0xa5&&data[5459]==0xa5);
    assert(media_read("/photo.bin",data,15000)&&data[0]==0x81);
    assert(!media_read("/../photo.bin",data,15000));
    mounted=false;assert(!media_read("/photo.bin",data,15000));
    media_config_t c;media_defaults(&c);assert(media_valid(&c)&&c.nav.count==7&&!media_has(&c.nav,4));
    const char *art[3]={"/ART0.BIN","",""};
    assert(!media_bind_theme(&c,art,"/photo.bin"));
    mounted=true;
    assert(media_bind_theme(&c,art,"/photo.bin")&&media_valid(&c)&&c.nav.count==7);
    assert(!strcmp(c.wallpaper,"/photo.bin")&&!strcmp(c.portrait[0],art[0]));
    media_config_t prev=c;
    art[2]="/ART0.BIN";
    assert(!media_bind_theme(&c,art,"")&&!memcmp(&prev,&c,sizeof c));
    art[2]="";
    assert(!media_bind_theme(&c,art,"/../photo.bin")&&!memcmp(&prev,&c,sizeof c));
    puts("PASS theme assets, missing SD, wrong size, traversal, preservation");
    c.nav.seconds=9;assert(!media_valid(&c));c.nav.seconds=10;assert(media_valid(&c));
    c.nav.boot=4;assert(!media_valid(&c));c.nav.boot=0;
    strcpy(c.wallpaper,"/../a");assert(!media_valid(&c));strcpy(c.wallpaper,"/b");assert(media_valid(&c));
    strcpy(c.portrait[0],"/../a");assert(!media_valid(&c));
    puts("P6.8 actual SD-path loader: missing, short, oversized, valid, full-screen, traversal, absent card and config checks OK");
}
