#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "rlcd.c"
int main(void){
    s_fb_len=RLCD_WIDTH*RLCD_HEIGHT/8;
    s_fb=malloc(s_fb_len);
    unsigned char frame[15000];
    rlcd_clear(RLCD_WHITE);
    rlcd_set_pixel(0,0,RLCD_BLACK);
    rlcd_set_pixel(399,299,RLCD_BLACK);
    assert(!rlcd_copy_panel_frame(frame,14999));
    assert(rlcd_copy_panel_frame(frame,sizeof frame));
    for(int y=0;y<300;y++)for(int x=0;x<400;x++){
        int inv=299-y;
        int ink=!(frame[(x/2)*75+inv/4] & (1<<(7-((inv%4)*2+x%2))));
        assert(ink==((x==0&&y==0)||(x==399&&y==299)));
    }
    free(s_fb);puts("Panel raw copy and web decode coordinates OK");
}
