#include "pet_storage_path.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){
    char full[PET_SD_FULL_MAX], path[PET_SD_PATH_MAX+1];
    assert(pet_storage_path("/",full,true)&&!strcmp(full,"/sdcard"));
    assert(!pet_storage_path("/",full,false));
    assert(pet_storage_path("/photos/测试.png",full,false)&&!strcmp(full,"/sdcard/photos/测试.png"));
    const char *bad[]={"","x","/..","/../nvs","/a/../../x","/a/.","/a//b","/a/","/a\\b","/C:/x","/x. ","/ x","/x?","/x\n"};
    for(size_t i=0;i<sizeof bad/sizeof bad[0];i++)assert(!pet_storage_path(bad[i],full,true));
    assert(pet_storage_decode("%2Fphotos%2F%E6%B5%8B%E8%AF%95.png",path));
    assert(!strcmp(path,"/photos/测试.png"));
    assert(pet_storage_decode("%2F%2E%2E%2Fsecret",path)&&!pet_storage_path(path,full,false));
    assert(!pet_storage_decode("%00",path)&&!pet_storage_decode("%",path)&&!pet_storage_decode("%GG",path));
    char large[260];memset(large,'a',sizeof large);large[sizeof large-1]=0;large[0]='/';
    assert(!pet_storage_path(large,full,true)&&!pet_storage_decode(large,path));
    puts("SD path: traversal, invalid FAT names, percent UTF-8, root and length checks passed");
}
