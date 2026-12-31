#include <assert.h>
#include <string.h>
#include "pet_lyrics.h"
#include "pet_rotation.h"
int main(void){
 static lyric_frame_t f;
 static uint8_t b[LYRIC_BYTES];
 assert(lyrics_mode(&f,0)==LYRIC_WAITING);
 b[0]=0x81;b[LYRIC_BYTES-1]=0x10;
 lyrics_accept(&f,LYRIC_PLAYING,b,1000);
 assert(f.revision==1&&f.bits[0]==0x81&&f.bits[LYRIC_BYTES-1]==0x10);
 lyrics_accept(&f,LYRIC_PLAYING,b,6000);
 assert(f.revision==1&&lyrics_mode(&f,25999)==LYRIC_PLAYING&&lyrics_mode(&f,26000)==LYRIC_WAITING);
 lyrics_accept(&f,LYRIC_PAUSED,b,27000);
 assert(f.revision==2&&lyrics_mode(&f,27000)==LYRIC_PAUSED);
 lyrics_accept(&f,LYRIC_WAITING,0,28000);
 assert(lyrics_mode(&f,28000)==LYRIC_WAITING);
 assert(rotation_layout(1,true,0)==1&&rotation_layout(1,true,1800)==2&&rotation_layout(1,true,3600)==3 && rotation_layout(1,true,9000)==6 && rotation_layout(1,true,10800)==0);
 assert(rotation_layout(1,false,99999)==1);
}
