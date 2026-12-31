/* Exercise the actual settings load and commit against an in-memory NVS. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pet_settings.c"
static pet_settings_t saved;
static uint32_t stored_tiles[3];
static bool named;static uint8_t overlay;
static uint8_t old_combined=5,new_combined;
static bool new_exists=false,fail_commit=false;
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h){*h=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *out,size_t *n){if(!strcmp(key,"tiles111")){memcpy(out,stored_tiles,12);*n=12;return ESP_OK;}if(!saved.magic)return ESP_FAIL;memcpy(out,&saved,sizeof saved);*n=sizeof saved;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *in,size_t n){if(!strcmp(key,"tiles111")){if(!fail_commit)memcpy(stored_tiles,in,n);return ESP_OK;}if(!fail_commit)memcpy(&saved,in,n);return ESP_OK;}
esp_err_t nvs_get_u8(nvs_handle_t h,const char *key,uint8_t *out){
 if(!strcmp(key,"overlay1021")){*out=overlay;return ESP_OK;}
 if(!strcmp(key,"name1011")&&named){*out=1;return ESP_OK;}
 if(!strcmp(key,"layout62")){*out=old_combined;return ESP_OK;}
 if(!strcmp(key,"layout94")&&new_exists){*out=new_combined;return ESP_OK;}
 return ESP_FAIL;
}
esp_err_t nvs_get_u32(nvs_handle_t h,const char *key,uint32_t *out){return ESP_FAIL;}
esp_err_t nvs_set_u8(nvs_handle_t h,const char *key,uint8_t v){
 if(!strcmp(key,"overlay1021")){if(!fail_commit)overlay=v;return ESP_OK;}
 if(!strcmp(key,"name1011")){if(!fail_commit)named=true;return ESP_OK;}
 assert(!strcmp(key,"layout94"));if(!fail_commit){new_combined=v;new_exists=true;}return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h){return fail_commit?ESP_FAIL:ESP_OK;}
void nvs_close(nvs_handle_t h){}
int main(void){
 assert(pet_settings_init()==ESP_OK&&pet_settings_layout()==1&&pet_extra_display()==1);
 assert(!strcmp(s_settings.character_name,"四糸乃"));
 saved=s_settings;strcpy(saved.character_name,"旧名");strcpy(saved.wifi_ssid,"demo");
 assert(pet_settings_init()==ESP_OK&&!strcmp(s_settings.character_name,"四糸乃"));
 assert(!strcmp(s_settings.wifi_ssid,"demo")&&!strcmp(saved.character_name,"旧名"));
 assert(pet_settings_set_name("新名")==ESP_OK);
 assert(pet_settings_init()==ESP_OK&&!strcmp(s_settings.character_name,"新名"));
 fail_commit=true;
 assert(pet_settings_set_name("测试")==ESP_FAIL&&!strcmp(s_settings.character_name,"新名"));
 fail_commit=false;
 assert(pet_settings_apply_layout(5)==ESP_OK&&pet_settings_layout()==5&&pet_extra_display()==0);
 assert(new_exists&&new_combined==5&&old_combined==5);
 assert(pet_set_extra_display(1)==ESP_OK&&new_combined==13);
 assert(pet_settings_init()==ESP_OK&&pet_settings_layout()==5&&pet_extra_display()==1);
 assert(pet_settings_apply_layout(6)==ESP_OK && new_combined==6);
 assert(pet_set_extra_display(1)==ESP_OK&&new_combined==14);
 assert(pet_settings_init()==ESP_OK&&pet_settings_layout()==6&&pet_extra_display()==1);
 assert(pet_settings_apply_layout(7)==ESP_ERR_INVALID_ARG);
 assert(pet_settings_apply_layout(5)==ESP_OK);
 assert(pet_home_art_slot(6)>2);
 fail_commit=true;assert(pet_settings_apply_layout(3)==ESP_FAIL&&pet_settings_layout()==5);
 fail_commit=false;
 for(unsigned mask=0;mask<8;mask++){
   assert(pet_set_extra_display(mask*2+1)==ESP_OK);
   assert(pet_settings_apply_layout(6)==ESP_OK);
   assert(pet_settings_init()==ESP_OK&&pet_extra_display()==mask*2&&pet_settings_layout()==6);
 }
 for(unsigned i=0;i<=8;i++){
   assert(pet_set_extra_display(i*16+15)==ESP_OK);
   assert(pet_settings_init()==ESP_OK&&pet_extra_display()==i*16+15);
 }
 assert(pet_set_extra_display(144)==ESP_ERR_INVALID_ARG);
 uint32_t coords[]={1,5121,153488},readout[3]; assert(pet_tiles_set(coords)==ESP_OK);assert(pet_settings_init()==ESP_OK);pet_tiles_get(readout);assert(!memcmp(coords,readout,12));coords[1]=401;assert(pet_tiles_set(coords)==ESP_ERR_INVALID_ARG);coords[1]=0;fail_commit=true;assert(pet_tiles_set(coords)==ESP_FAIL);fail_commit=false;pet_tiles_get(readout);assert(readout[1]==5121);
 new_combined=15;assert(pet_settings_init()==ESP_OK&&pet_settings_layout()==1&&pet_extra_display()==1);
 for(unsigned i=0;i<6;i++)assert(pet_home_art_slot(i)==i%3);
 puts("PASS: legacy layout62 migration, 7 themes, persist/reload, invalid/failed writes, portrait slots, old key preserved");
}
