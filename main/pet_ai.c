#include "pet_ai.h"
#include "pet_settings.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ITEM cJSON_GetObjectItemCaseSensitive
typedef struct {size_t used;bool overflow;char bytes[16384];} reply_t;
static esp_err_t collect(esp_http_client_event_t *event){
    if(event->event_id!=HTTP_EVENT_ON_DATA)return ESP_OK;
    reply_t *r=event->user_data;
    if(event->data_len<0 || (size_t)event->data_len>=sizeof r->bytes-r->used){
        r->overflow=true;
        return ESP_FAIL;
    }
    memcpy(r->bytes+r->used,event->data,event->data_len);
    r->used+=event->data_len;
    return ESP_OK;
}
static cJSON *extract(cJSON *root,bool balance){
    if(balance){
        cJSON *list=ITEM(root,"balance_infos"),*row=NULL;
        cJSON *out=cJSON_CreateObject();
        if(!out)return NULL;
        cJSON *entries=cJSON_AddArrayToObject(out,"balances");
        cJSON_ArrayForEach(row,list){
            cJSON *amount=ITEM(row,"total_balance"),*unit=ITEM(row,"currency");
            if(!cJSON_IsString(amount)||!cJSON_IsString(unit))continue;
            cJSON *entry=cJSON_CreateObject();
            cJSON_AddStringToObject(entry,"amount",amount->valuestring);
            cJSON_AddStringToObject(entry,"currency",unit->valuestring);
            cJSON_AddItemToArray(entries,entry);
        }
        if(cJSON_GetArraySize(entries)>0)return out;
        cJSON_Delete(out);
        return NULL;
    }
    cJSON *choice=cJSON_GetArrayItem(ITEM(root,"choices"),0);
    cJSON *text=ITEM(ITEM(choice,"message"),"content");
    if(!cJSON_IsString(text)||!text->valuestring[0])return NULL;
    cJSON *out=cJSON_CreateObject();
    cJSON_AddStringToObject(out,"reply",text->valuestring);
    cJSON *tokens=ITEM(ITEM(root,"usage"),"total_tokens");
    if(cJSON_IsNumber(tokens))cJSON_AddNumberToObject(out,"tokens",tokens->valuedouble);
    return out;
}
static char *make_body(const char *model,const char *prompt){
    cJSON *b=cJSON_CreateObject(),*msg=cJSON_CreateObject();
    cJSON *arr=cJSON_AddArrayToObject(b,"messages");
    if(!arr||!msg||!cJSON_AddStringToObject(b,"model",model)||
       !cJSON_AddStringToObject(msg,"role","user")||
       !cJSON_AddStringToObject(msg,"content",prompt)||!cJSON_AddItemToArray(arr,msg)){
        cJSON_Delete(msg);cJSON_Delete(b);return NULL;
    }
    char *s=cJSON_PrintUnformatted(b);
    cJSON_Delete(b);
    return s;
}
cJSON *pet_ai_request(bool balance,const char *prompt,const char **error){
    pet_settings_t s;
    pet_settings_get(&s);
    *error="请保存 HTTPS 接口、密钥和模型";
    char *base=s.ai_base_url;
    size_t n=strlen(base);
    while(n && base[n-1]=='/')base[--n]=0;
    if(n<=8||strncmp(base,"https://",8)||strpbrk(base,"@?#\\")||
        !s.ai_api_key[0]||(!balance&&!s.ai_model[0]))return NULL;
    char url[180],auth[280];
    if(balance){
        if(strcmp(base,"https://api.deepseek.com")&&strcmp(base,"https://api.deepseek.com/v1")){
            *error="余额查询仅适用于 DeepSeek 官方接口";return NULL;
        }
        strcpy(url,"https://api.deepseek.com/user/balance");
    }else snprintf(url,sizeof url,"%s/chat/completions",base);
    snprintf(auth,sizeof auth,"Bearer %s",s.ai_api_key);
    *error="内存不足或接口初始化失败";
    char *payload=balance?NULL:make_body(s.ai_model,prompt);
    if(!balance&&!payload)return NULL;
    reply_t *r=calloc(1,sizeof *r);
    if(!r){free(payload);return NULL;}
    esp_http_client_config_t cfg={.url=url,.method=balance?HTTP_METHOD_GET:HTTP_METHOD_POST,
        .event_handler=collect,.user_data=r,.timeout_ms=20000,.disable_auto_redirect=true,
        .crt_bundle_attach=esp_crt_bundle_attach};
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    cJSON *result=NULL;
    if(!h)goto done;
    if(esp_http_client_set_header(h,"Authorization",auth)!=ESP_OK)goto done;
    if(payload && (esp_http_client_set_header(h,"Content-Type","application/json")!=ESP_OK ||
        esp_http_client_set_post_field(h,payload,strlen(payload))!=ESP_OK))goto done;
    esp_err_t e=esp_http_client_perform(h);
    int status=esp_http_client_get_status_code(h);
    if(r->overflow)*error="回复超出 16 KB，请要求简短回答";
    else if(e!=ESP_OK)*error="请求失败，请检查网络、接口地址与校时";
    else if(status!=200)*error=status==401?"密钥无效":status==429?"请求过于频繁，请稍后再试":"服务请求失败，请检查模型、配额及接口地址";
    else{
        cJSON *root=cJSON_Parse(r->bytes);
        if(root)result=extract(root,balance);
        cJSON_Delete(root);
        *error="没有可显示的回复或余额";
    }
done:
    if(h)esp_http_client_cleanup(h);
    free(payload);free(r);
    return result;
}
