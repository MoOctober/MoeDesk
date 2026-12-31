#include "pet_media.h"
#include "pet_sdcard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static media_config_t config;
static SemaphoreHandle_t mutex;
static atomic_uint rev;
void media_defaults(media_config_t *c){
    memset(c,0,sizeof *c);c->magic=MEDIA_MAGIC;
    c->nav.count=7;
    for(unsigned i=0;i<4;i++)c->nav.order[i]=i;
    for(unsigned i=4;i<7;i++)c->nav.order[i]=i+1;
    c->nav.boot=0;
}
bool media_interval(unsigned v){return v==0||(v>=10&&v<=600);}
bool media_has(const media_nav_t *n,unsigned page){
    if(n->count>MEDIA_PAGES)return false;
    for(unsigned i=0;i<n->count;i++)if(n->order[i]==page)return true;
    return false;
}
unsigned media_next(const media_nav_t *n,unsigned page){
    if(!n->count||n->count>MEDIA_PAGES)return 0;
    for(unsigned i=0;i<n->count;i++)if(n->order[i]==page)return n->order[(i+1)%n->count];
    return n->boot;
}
size_t media_art_bytes(unsigned slot){return slot<2?5460:slot==2?4512:0;}
static bool valid_path(const char *p,bool empty){
    if(!memchr(p,0,MEDIA_PATH_BYTES))return false;
    if(!*p)return empty;
    char path[PET_SD_FULL_MAX];
    return pet_storage_path(p,path,false);
}
bool media_valid(const media_config_t *c){
    if(!c||c->magic!=MEDIA_MAGIC||!c->nav.count||c->nav.count>MEDIA_ACTIVE_PAGES||
       !media_interval(c->nav.seconds)||!media_has(&c->nav,c->nav.boot))return false;
    unsigned seen=0;
    for(unsigned i=0;i<c->nav.count;i++){
        unsigned p=c->nav.order[i];if(p>=MEDIA_ACTIVE_PAGES||(seen&(1u<<p)))return false;seen|=1u<<p;
    }
    for(unsigned i=0;i<3;i++)if(!valid_path(c->portrait[i],true))return false;
    if(!valid_path(c->wallpaper,true))return false;
    return true;
}
bool media_file_valid(const char *path,size_t n){
    char full[PET_SD_FULL_MAX];struct stat st;
    return pet_sdcard_available()&&pet_storage_path(path,full,false)&&
        stat(full,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>=0&&(size_t)st.st_size==n;
}
/* Validate every binding before touching the draft. Preserve page order and boot page. */
bool media_bind_theme(media_config_t *cfg,const char *art[3],const char *wall){
    if(!cfg||!art||!wall||strlen(wall)>=MEDIA_PATH_BYTES||
       (*wall&&!media_file_valid(wall,MEDIA_PHOTO_BYTES)))return false;
    for(unsigned i=0;i<3;i++){
        if(!art[i]||strlen(art[i])>=MEDIA_PATH_BYTES||
           (*art[i]&&!media_file_valid(art[i],media_art_bytes(i))))return false;
    }
    memset(cfg->wallpaper,0,sizeof cfg->wallpaper);
    strcpy(cfg->wallpaper,wall);
    memset(cfg->portrait,0,sizeof cfg->portrait);
    for(unsigned i=0;i<3;i++)strcpy(cfg->portrait[i],art[i]);
    return true;
}
bool media_read(const char *path,uint8_t *out,size_t n){
    char full[PET_SD_FULL_MAX];
    if(!out||!pet_sdcard_available()||!pet_storage_path(path,full,false))return false;
    FILE *f=fopen(full,"rb");if(!f)return false;
    bool ok=fread(out,1,n,f)==n&&fgetc(f)==EOF&&!ferror(f);fclose(f);return ok;
}
/* Previous on-flash structure. Discard album page/order; preserve portraits
 * and all other enabled pages. Old SD files and old NVS key remain intact. */
typedef struct {uint8_t count,order[5],boot;uint16_t seconds;} old_nav_t;
typedef struct {uint32_t magic;old_nav_t nav;uint8_t album_count;uint16_t album_seconds;
    char portrait[3][MEDIA_PATH_BYTES];char album[8][MEDIA_PATH_BYTES];} old_media_t;
esp_err_t media_init(void){
    mutex=xSemaphoreCreateMutex();if(!mutex)return ESP_ERR_NO_MEM;
    media_defaults(&config);
    nvs_handle_t h;bool loaded_ok=false;
    if(nvs_open("media7",NVS_READONLY,&h)==ESP_OK){
        static media_config_t loaded;size_t n=sizeof loaded;
        if(nvs_get_blob(h,"config",&loaded,&n)==ESP_OK&&n==sizeof loaded&&loaded.nav.count<=MEDIA_PAGES){
            unsigned kept=0;for(unsigned i=0;i<loaded.nav.count;i++)if(loaded.nav.order[i]!=8)loaded.nav.order[kept++]=loaded.nav.order[i];
            loaded.nav.count=kept;if(!kept){loaded.nav.count=1;loaded.nav.order[0]=0;}
            if(loaded.nav.boot==8)loaded.nav.boot=loaded.nav.order[0];
            if(media_valid(&loaded)){config=loaded;loaded_ok=true;}
        }
        nvs_close(h);
    }
    if(!loaded_ok&&nvs_open("media6",NVS_READONLY,&h)==ESP_OK){
        static old_media_t old;size_t n=sizeof old;
        if(nvs_get_blob(h,"config",&old,&n)==ESP_OK&&n==sizeof old&&old.magic==0x364D444DU&&old.nav.count<=5){
            media_config_t c;media_defaults(&c);c.nav.count=0;
            for(unsigned i=0;i<old.nav.count;i++){unsigned p=old.nav.order[i];if(p<4&&!media_has(&c.nav,p))c.nav.order[c.nav.count++]=p;}
            if(!c.nav.count)c.nav.order[c.nav.count++]=0;
            c.nav.boot=media_has(&c.nav,old.nav.boot)?old.nav.boot:c.nav.order[0];
            c.nav.seconds=media_interval(old.nav.seconds)?old.nav.seconds:0;
            for(unsigned i=5;i<8;i++)c.nav.order[c.nav.count++]=i;
            for(unsigned i=0;i<3;i++)if(valid_path(old.portrait[i],true))memcpy(c.portrait[i],old.portrait[i],MEDIA_PATH_BYTES);
            if(media_valid(&c))config=c;
        }
        nvs_close(h);
    }
    atomic_store(&rev,1);return ESP_OK;
}
void media_get(media_config_t *c){xSemaphoreTake(mutex,portMAX_DELAY);*c=config;xSemaphoreGive(mutex);}
void media_nav_get(media_nav_t *n){xSemaphoreTake(mutex,portMAX_DELAY);*n=config.nav;xSemaphoreGive(mutex);}
uint32_t media_revision(void){return atomic_load(&rev);}
void media_touch(void){atomic_fetch_add(&rev,1);}
esp_err_t media_save(const media_config_t *c){
    if(!media_valid(c))return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;esp_err_t e=nvs_open("media7",NVS_READWRITE,&h);
    if(e!=ESP_OK)return e;
    e=nvs_set_blob(h,"config",c,sizeof *c);
    if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);
    if(e==ESP_OK){xSemaphoreTake(mutex,portMAX_DELAY);config=*c;media_touch();xSemaphoreGive(mutex);}
    return e;
}
