// Minimal declarations for the Linux host's libcjson.so.1
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct cJSON {struct cJSON *next,*prev,*child;int type;char *valuestring;int valueint;double valuedouble;char *string;} cJSON;
cJSON *cJSON_Parse(const char*), *cJSON_GetObjectItemCaseSensitive(const cJSON*,const char*),*cJSON_GetArrayItem(const cJSON*,int);
cJSON *cJSON_CreateObject(void),*cJSON_AddArrayToObject(cJSON*,const char*),*cJSON_AddStringToObject(cJSON*,const char*,const char*),*cJSON_AddNumberToObject(cJSON*,const char*,double);
int cJSON_AddItemToArray(cJSON*,cJSON*),cJSON_GetArraySize(const cJSON*),cJSON_IsString(const cJSON*),cJSON_IsNumber(const cJSON*);
char *cJSON_PrintUnformatted(const cJSON*);
void cJSON_Delete(cJSON*);
#define cJSON_ArrayForEach(a,l) for(a=(l)?(l)->child:NULL;a;a=a->next)
#define ITEM cJSON_GetObjectItemCaseSensitive
#include "parse.inc"
int main(void){
 char *body=make_body("demo","a\"b");
 cJSON *b=cJSON_Parse(body);
 assert(!strcmp(ITEM(cJSON_GetArrayItem(ITEM(b,"messages"),0),"content")->valuestring,"a\"b"));
 assert(!extract(b,false));cJSON_Delete(b);free(body);
 b=cJSON_Parse("{\"choices\":[{\"message\":{\"content\":\"测试\"}}]}");
 cJSON *o=extract(b,false);assert(!ITEM(o,"tokens")&&!strcmp(ITEM(o,"reply")->valuestring,"测试"));cJSON_Delete(o);
 cJSON_Delete(b);
 b=cJSON_Parse("{\"choices\":[{\"message\":{\"content\":\"OK\"}}],\"usage\":{\"total_tokens\":18}}");
 o=extract(b,false);assert(ITEM(o,"tokens")->valueint==18);cJSON_Delete(o);cJSON_Delete(b);
 b=cJSON_Parse("{\"balance_infos\":[{\"currency\":\"CNY\",\"total_balance\":\"0\"},{\"currency\":\"USD\",\"total_balance\":\"3\"}]}");
 o=extract(b,true);assert(cJSON_GetArraySize(ITEM(o,"balances"))==2);cJSON_Delete(o);cJSON_Delete(b);
 puts("AI message escaping, usage and currencies OK");
}
