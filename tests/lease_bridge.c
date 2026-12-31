/* Host shim around the actual firmware lease and frame packing implementation. */
#include "pet_lyrics.h"
#include <string.h>
static lyric_bus_t bus;
void reset_bus(void){memset(&bus,0,sizeof bus);}
int select_source(int policy,uint64_t now){return lyrics_select(&bus,(lyric_source_t)policy,now);}
int submit(int source,const char *client,int mode,const unsigned char *data,uint64_t now){
    return lyrics_submit(&bus,(lyric_source_t)source,client,(lyric_mode_t)mode,data,now);
}
int owner(uint64_t now){return lyrics_owner(&bus,now);}
int mode(uint64_t now){return lyrics_mode(&bus.frame,now);}
unsigned revision(void){return bus.frame.revision;}
const unsigned char *pixels(void){return bus.frame.bits;}
