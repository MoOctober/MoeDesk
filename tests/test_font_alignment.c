/* Host regression: metrics, glyph bounds, common baseline, framebuffer. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rlcd.c"

static int glyph_ink(const cjk_font_t *f, text_glyph_t g, unsigned x,unsigned y) {
    return !(g.data[y*f->row_bytes+x/8] & (0x80u>>(x%8)));
}
static int bottom(const cjk_font_t *f,text_glyph_t g) {
    int last=-1;
    for(unsigned y=0;y<f->h;y++)
        for(unsigned x=0;x<g.advance;x++) if(glyph_ink(f,g,x,y))last=y;
    return last;
}
static int pixel(unsigned x,unsigned y) {
    unsigned inv=RLCD_HEIGHT-1-y;
    unsigned index=(x/2)*(RLCD_HEIGHT/4)+inv/4;
    return !(s_fb[index] & (1U<<(7-((inv%4)*2+x%2))));
}
int main(void) {
    s_fb_len=RLCD_WIDTH*RLCD_HEIGHT/8;
    s_fb=calloc(1,s_fb_len);assert(s_fb);
    for(int sz=0;sz<3;sz++){
        const cjk_font_t *f=&g_cjk_fonts[sz];
        unsigned digit=text_glyph(f,sz,'0').advance;
        for(unsigned i=1;i<ALIGNED_COUNT;i++)assert(aligned_cps[i-1]<aligned_cps[i]);
        for(unsigned i=0;i<ALIGNED_COUNT;i++){
            text_glyph_t g=text_glyph(f,sz,aligned_cps[i]);
            assert(g.data && g.advance>0 && g.advance<=f->w);
            for(unsigned y=0;y<f->h;y++)
                for(unsigned x=g.advance;x<f->w;x++)assert(!glyph_ink(f,g,x,y));
        }
        for(char c='0';c<='9';c++)assert(text_glyph(f,sz,c).advance==digit);
        assert(rlcd_text_width_sz("00:00",sz)==rlcd_text_width_sz("19:52",sz));
        assert(rlcd_text_width_sz("中日",sz)==2*f->w);
        assert(rlcd_text_width_sz("😀",sz)==f->w);
        assert(rlcd_text_width_sz("MoeDesk",sz)==
               rlcd_text_width_sz("Moe",sz)+rlcd_text_width_sz("Desk",sz));
        int base=bottom(f,text_glyph(f,sz,'M'));
        assert(abs(base-bottom(f,text_glyph(f,sz,'D')))<=1);
        assert(abs(base-bottom(f,text_glyph(f,sz,'e')))<=1);
        assert(bottom(f,text_glyph(f,sz,'g'))>base);
        assert(bottom(f,text_glyph(f,sz,' '))==-1);
        const char *sample="MoeDesk 16:32 Wi-Fi 95% 中日，。gyp";
        unsigned expected=rlcd_text_width_sz(sample,sz);
        assert(expected+4<RLCD_WIDTH);
        rlcd_clear(RLCD_WHITE);
        rlcd_draw_text_sz(4,10,sample,sz,RLCD_BLACK);
        unsigned n=0;
        for(unsigned y=0;y<RLCD_HEIGHT;y++)for(unsigned x=0;x<RLCD_WIDTH;x++)
            if(pixel(x,y)){assert(x>=4&&x<expected+4&&y>=10&&y<10+f->h);n++;}
        assert(n>0);
        rlcd_clear(RLCD_BLACK);
        rlcd_draw_text_sz(4,10,sample,sz,RLCD_WHITE);
        unsigned inverse=0;
        for(unsigned y=0;y<RLCD_HEIGHT;y++)for(unsigned x=0;x<RLCD_WIDTH;x++)
            if(!pixel(x,y)){assert(x>=4&&x<expected+4&&y>=10&&y<10+f->h);inverse++;}
        assert(inverse==n);
        rlcd_clear(RLCD_WHITE);
        rlcd_draw_text_sz(398,299,"MoeDesk",sz,RLCD_BLACK);
        for(unsigned y=0;y<RLCD_HEIGHT;y++)for(unsigned x=0;x<RLCD_WIDTH;x++)
            if(pixel(x,y))assert(x>=398&&y==299);
    }
    assert(rlcd_text_width_sz("MoeDesk",(rlcd_font_size_t)-1)==0);
    free(s_fb);
    puts("PASS: three sizes, 533 aligned glyphs, baseline/descenders, tabular digits, spacing, CJK width, bounds, reverse color, clipping.");
}
