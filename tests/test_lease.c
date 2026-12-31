#include "pet_lyrics.h"
#include <assert.h>
#include <string.h>
int main(void){
 static lyric_bus_t bus;
 static uint8_t bits[LYRIC_BYTES];
 const char *a="0123456789abcdef0123456789abcdef",*b="11111111111111111111111111111111";
 assert(!lyrics_client_valid(LYRIC_WINDOWS,"bad"));
 assert(lyrics_owner(&bus,0)==LYRIC_AUTO);
 bits[0]=0xf0;
 assert(lyrics_submit(&bus,LYRIC_WINDOWS,a,LYRIC_PLAYING,bits,1));
 assert(bus.frame.revision==1&&lyrics_owner(&bus,1)==LYRIC_WINDOWS);
 assert(!lyrics_submit(&bus,LYRIC_ANDROID,b,LYRIC_PLAYING,bits,2));
 assert(!lyrics_submit(&bus,LYRIC_WINDOWS,b,LYRIC_WAITING,NULL,2));
 assert(!lyrics_submit(&bus,LYRIC_LEGACY,"legacy",LYRIC_WAITING,NULL,3));
 assert(lyrics_submit(&bus,LYRIC_WINDOWS,a,LYRIC_PLAYING,bits,5000));
 assert(bus.frame.revision==1);
 assert(!lyrics_submit(&bus,LYRIC_WEB,b,LYRIC_PLAYING,bits,24999));
 assert(lyrics_submit(&bus,LYRIC_WEB,b,LYRIC_PAUSED,bits,25000));
 assert(lyrics_owner(&bus,25000)==LYRIC_WEB);
 assert(lyrics_select(&bus,LYRIC_ANDROID,25001));
 assert(lyrics_owner(&bus,25001)==LYRIC_AUTO);
 assert(!lyrics_submit(&bus,LYRIC_WINDOWS,a,LYRIC_PLAYING,bits,25002));
 assert(!lyrics_submit(&bus,LYRIC_LEGACY,"legacy",LYRIC_PLAYING,bits,25002));
 assert(lyrics_submit(&bus,LYRIC_ANDROID,b,LYRIC_PLAYING,bits,25002));
 assert(!lyrics_submit(&bus,LYRIC_ANDROID,a,LYRIC_PLAYING,bits,25003));
 assert(lyrics_submit(&bus,LYRIC_ANDROID,b,LYRIC_WAITING,NULL,25004));
 assert(lyrics_owner(&bus,25004)==LYRIC_AUTO);
 assert(lyrics_select(&bus,LYRIC_AUTO,25005));
 assert(lyrics_submit(&bus,LYRIC_LEGACY,"legacy",LYRIC_PLAYING,bits,25006));
 assert(!lyrics_select(&bus,LYRIC_LEGACY,25007));
}
