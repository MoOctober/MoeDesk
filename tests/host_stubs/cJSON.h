#pragma once
typedef struct cJSON {struct cJSON *next,*prev,*child;int type;char *valuestring;int valueint;double valuedouble;char *string;} cJSON;
cJSON *cJSON_Parse(const char *);
cJSON *cJSON_ParseWithOpts(const char *,const char **,int);
cJSON *cJSON_GetObjectItemCaseSensitive(const cJSON*,const char*);
cJSON *cJSON_CreateObject(void),*cJSON_AddStringToObject(cJSON*,const char*,const char*),*cJSON_AddNumberToObject(cJSON*,const char*,double);
int cJSON_GetArraySize(const cJSON*),cJSON_IsString(const cJSON*),cJSON_IsArray(const cJSON*),cJSON_IsNumber(const cJSON*);
void cJSON_Delete(cJSON*);
#define cJSON_ArrayForEach(a,l) for(a=(l)?(l)->child:NULL;a;a=a->next)
cJSON *cJSON_CreateArray(void);
int cJSON_AddItemToArray(cJSON*,cJSON*);
char *cJSON_PrintUnformatted(const cJSON*);
