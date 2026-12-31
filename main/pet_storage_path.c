#include "pet_storage_path.h"
#include <string.h>
#include <stdio.h>

bool pet_storage_path(const char *p,char full[PET_SD_FULL_MAX],bool allow_root){
    if(!p||p[0]!='/'||strlen(p)>PET_SD_PATH_MAX)return false;
    if(!p[1]){if(!allow_root)return false;strcpy(full,PET_SD_PREFIX);return true;}
    const unsigned char *s=(const unsigned char*)p+1;
    size_t n=0;
    for(; ;s++){
        unsigned char c=*s;
        if(c=='/'||!c){
            if(!n||s[-1]=='.'||s[-1]==' ')return false;
            if(!c)break;
            n=0;continue;
        }
        if(c<32||c==127||strchr("\\:\"*?<>|",c))return false;
        /* FatFs accepts leading spaces in some configurations; reject to
         * avoid surprising aliases and accidental edits. */
        if(!n&&c==' ')return false;
        n++;
    }
    snprintf(full,PET_SD_FULL_MAX,PET_SD_PREFIX "%s",p);
    return true;
}
static int hex(unsigned char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
bool pet_storage_decode(const char *s,char out[PET_SD_PATH_MAX+1]){
    size_t n=0;
    if(!s)return false;
    while(*s){
        unsigned char c=*s++;
        if(c=='%'){
            if(!s[0]||!s[1])return false;
            int a=hex(s[0]),b=hex(s[1]);
            if(a<0||b<0)return false;
            c=(unsigned char)(a*16+b);s+=2;
        }
        if(!c||n>=PET_SD_PATH_MAX)return false;
        out[n++]=(char)c;
    }
    out[n]=0;return true;
}
