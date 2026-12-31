#define ESP_PLATFORM 1
#include <assert.h>
#include <stdlib.h>
#include "pet_usb.c"
#include "pet_usb_wire.c"
void pet_health_read(pet_health_t *h){
    *h=(pet_health_t){UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,2,UINT32_MAX,UINT32_MAX,UINT32_MAX};
}
static uint8_t out[400];static size_t written;static bool allow=true;static unsigned pushed,lyrics,page;
esp_err_t pet_rtc_set(uint8_t y,uint8_t m,uint8_t d,uint8_t h,uint8_t min,uint8_t sec){assert(y==28&&m==2&&d==29);return ESP_OK;}
bool pet_settings_password_is_set(void){return true;}
bool pet_settings_password_ok(const char *s){return !strcmp(s,"test-pass");}
bool lyrics_client_valid(lyric_source_t s,const char *id){return s==LYRIC_WINDOWS&&strlen(id)==32;}
const char *lyrics_source_name(lyric_source_t s){return s==LYRIC_WINDOWS?"windows":"auto";}
void pet_lyrics_sources(lyric_source_t *policy,lyric_source_t *owner){*policy=LYRIC_WINDOWS;*owner=LYRIC_WINDOWS;}
bool pet_lyrics_set(lyric_source_t s,const char *id,lyric_mode_t m,const uint8_t *b){assert(s==LYRIC_WINDOWS);if(m==LYRIC_PLAYING)assert(b&&b[0]==0x55&&b[LYRIC_BYTES-1]==0x55);lyrics++;return allow;}
bool pet_lyrics_select(lyric_source_t s){return s==LYRIC_WINDOWS;}
bool pet_app_select(pet_page_t p){page=p;return true;}
bool office_push(const office_metrics_t *m){pushed++;return m->cpu==12&&m->dns==-1;}
esp_err_t usb_serial_jtag_driver_install(const usb_serial_jtag_driver_config_t *c){return ESP_OK;}
esp_err_t usb_serial_jtag_driver_uninstall(void){return ESP_OK;}
int usb_serial_jtag_read_bytes(void *p,size_t n,int t){return 0;}
int usb_serial_jtag_write_bytes(const void *p,size_t n,int t){assert(written+n<=sizeof out);memcpy(out+written,p,n);written+=n;return n;}
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out){return pdPASS;}
static void process(uint8_t op,const char *pass,const uint8_t *data,size_t len,bool damage,unsigned expected){
    static uint8_t req[USB_WIRE_MAX];uint8_t h[10];size_t n=strlen(pass);
    memcpy(req,"1234",4);req[4]=op;req[5]=n;memset(req+6,'a',32);memcpy(req+38,pass,n);if(len)memcpy(req+38+n,data,len);
    size_t total=38+n+len;usb_wire_header(h,"MD8!",req,total);if(damage)h[6]^=1;
    written=0;
    for(int i=0;i<10;i++)assert(!usb_wire_byte(&parser,h[i]));
    for(size_t i=0;i<total;i++)if(usb_wire_byte(&parser,req[i])){dispatch(parser.data,parser.length);usb_wire_reset(&parser);}
    if(damage){assert(!written);return;}
    assert(written>=16&&!memcmp(out,"MR8!",4)&&!memcmp(out+10,"1234",4));
    assert((unsigned)(out[14]|out[15]<<8)==expected&&usb_crc(out+10,written-10)==usb_u32(out+6));
}
int main(void){
    assert(usb_crc((uint8_t*)"123456789",9)==0xcbf43926);
    for(const char *s="boot MDjunk";*s;s++)assert(!usb_wire_byte(&parser,*s));
    process(1,"test-pass",NULL,0,false,200);
    assert(written<=310);
    if(getenv("MOEDESK_TEST_FRAME")){
        FILE *f=fopen(getenv("MOEDESK_TEST_FRAME"),"wb");
        assert(f && fwrite(out,1,written,f)==written && fclose(f)==0);
    }
    out[written]=0;
    assert(strstr((char*)out+16,"\"health\":{")&&strstr((char*)out+16,"\"wr\":4294967295}}"));
    process(1,"wrong",NULL,0,false,401);
    assert(written==18);
    process(1,"test-pass",NULL,0,true,0);
    static uint8_t data[LYRIC_BYTES+1];memset(data,0x55,sizeof data);data[0]=1;
    process(2,"test-pass",data,sizeof data,false,200);assert(lyrics==1);
    allow=false;process(2,"test-pass",data,sizeof data,false,409);allow=true;
    process(3,"test-pass",NULL,0,false,200);
    uint8_t pg=7;process(5,"test-pass",&pg,1,false,200);assert(page==7);
    uint8_t metrics[40]={12};memset(metrics+36,0xff,4);process(6,"test-pass",metrics,40,false,200);assert(pushed==1);
    uint8_t date[]={28,2,29,12,34,56};process(7,"test-pass",date,6,false,200);date[0]=27;process(7,"test-pass",date,6,false,400);
    process(99,"test-pass",NULL,0,false,400);
    puts("P8 USB real C framing, CRC, auth, full lyric bitmap, source conflict, page, telemetry and unknown operation passed");
}
