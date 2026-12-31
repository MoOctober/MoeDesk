#include "pet_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "rlcd.h"
#include "pet_config.h"
#include "pet_weather.h"
#include "content_config.h"
#include "art_yoshino.h"
#include "pet_layout.h"

/* ---------- compact weather glyphs (26 x 20) ---------- */

/* Sun in a 26 x 20 box. Rays are 1 or 2 px wide: single-pixel diagonals read
 * as noise on a 1-bit panel, so the main sun uses doubled rays. */
static void wx_sun(uint16_t cx, uint16_t cy, uint16_t r_disc, uint16_t r_in,
                   uint16_t r_out, uint8_t thick)
{
    rlcd_draw_disc(cx, cy, r_disc, RLCD_BLACK);
    for (int d = 0; d < 8; d++) {
        float a = (float)d * 0.7853982f;   /* 45 degree steps */
        float ca = cosf(a);
        float sa = sinf(a);
        int x0 = (int)((float)cx + (float)r_in * ca + 0.5f);
        int y0 = (int)((float)cy + (float)r_in * sa + 0.5f);
        int x1 = (int)((float)cx + (float)r_out * ca + 0.5f);
        int y1 = (int)((float)cy + (float)r_out * sa + 0.5f);
        for (int t = 0; t < thick; t++) {
            rlcd_draw_line((uint16_t)(x0 + t), (uint16_t)y0,
                           (uint16_t)(x1 + t), (uint16_t)y1, RLCD_BLACK);
        }
    }
}

/* Cloud spanning x+2 .. x+24 and y+1 .. y+13. */
static void wx_cloud(uint16_t x, uint16_t y)
{
    rlcd_draw_disc((uint16_t)(x + 6), (uint16_t)(y + 8), 4, RLCD_BLACK);
    rlcd_draw_disc((uint16_t)(x + 13), (uint16_t)(y + 6), 6, RLCD_BLACK);
    rlcd_draw_disc((uint16_t)(x + 20), (uint16_t)(y + 9), 4, RLCD_BLACK);
    rlcd_fill_rect((uint16_t)(x + 4), (uint16_t)(y + 8), 18, 5, RLCD_BLACK);
}

static void draw_weather_icon(const pet_state_t *s, uint16_t x, uint16_t y)
{
    if (!s->weather_valid) {
        /* No data: a crossed 14 x 10 box keeps the slot occupied without
         * inventing a weather type, and reads the same as the crossed-out
         * WiFi and battery glyphs next to it. */
        rlcd_draw_rect((uint16_t)(x + 6), (uint16_t)(y + 5), 14, 10, RLCD_BLACK);
        rlcd_draw_line((uint16_t)(x + 7), (uint16_t)(y + 13),
                       (uint16_t)(x + 18), (uint16_t)(y + 6), RLCD_BLACK);
        return;
    }
    int w = s->wmo;
    if (w == 0) {
        wx_sun((uint16_t)(x + 13), (uint16_t)(y + 9), 5, 7, 9, 2);
    } else if (w >= 1 && w <= 3) {
        wx_sun((uint16_t)(x + 7), (uint16_t)(y + 5), 3, 5, 7, 1);
        wx_cloud((uint16_t)(x + 4), (uint16_t)(y + 5));
    } else if (w == 45 || w == 48) {
        wx_cloud(x, y);
        rlcd_draw_line((uint16_t)(x + 3), (uint16_t)(y + 16),
                       (uint16_t)(x + 11), (uint16_t)(y + 16), RLCD_BLACK);
        rlcd_draw_line((uint16_t)(x + 15), (uint16_t)(y + 16),
                       (uint16_t)(x + 23), (uint16_t)(y + 16), RLCD_BLACK);
    } else if (w >= 51 && w <= 67) {
        wx_cloud(x, y);
        for (int i = 0; i < 3; i++) {
            rlcd_draw_line((uint16_t)(x + 7 + i * 6), (uint16_t)(y + 16),
                           (uint16_t)(x + 5 + i * 6), (uint16_t)(y + 19),
                           RLCD_BLACK);
        }
    } else if (w >= 71 && w <= 77) {
        wx_cloud(x, y);
        for (int i = 0; i < 3; i++) {
            rlcd_fill_rect((uint16_t)(x + 7 + i * 6), (uint16_t)(y + 16), 2, 2,
                           RLCD_BLACK);
        }
    } else if (w >= 80 && w <= 82) {
        wx_cloud(x, y);
        rlcd_draw_line((uint16_t)(x + 9), (uint16_t)(y + 16),
                       (uint16_t)(x + 7), (uint16_t)(y + 19), RLCD_BLACK);
        rlcd_draw_line((uint16_t)(x + 17), (uint16_t)(y + 16),
                       (uint16_t)(x + 15), (uint16_t)(y + 19), RLCD_BLACK);
    } else if (w >= 95) {
        wx_cloud(x, y);
        rlcd_draw_line((uint16_t)(x + 14), (uint16_t)(y + 15),
                       (uint16_t)(x + 10), (uint16_t)(y + 18), RLCD_BLACK);
        rlcd_draw_line((uint16_t)(x + 10), (uint16_t)(y + 18),
                       (uint16_t)(x + 15), (uint16_t)(y + 18), RLCD_BLACK);
        rlcd_draw_line((uint16_t)(x + 15), (uint16_t)(y + 18),
                       (uint16_t)(x + 11), (uint16_t)(y + 19), RLCD_BLACK);
    } else {
        rlcd_draw_text((uint16_t)(x + 8), (uint16_t)(y + 7), "WX", 1,
                       RLCD_BLACK);
    }
}

/* 8 x 11 humidity droplet, solid so it survives on the reflective panel. */
static void draw_droplet(uint16_t x, uint16_t y, uint8_t color)
{
    static const uint8_t rows[11] = {
        0x08, 0x08, 0x1C, 0x1C, 0x3E, 0x3E, 0x7F, 0x7F, 0x3E, 0x1C, 0x1C
    };
    for (uint8_t i = 0; i < 11; i++) {
        for (uint8_t b = 0; b < 8; b++) {
            if (rows[i] & (uint8_t)(0x80U >> b)) {
                rlcd_set_pixel((uint16_t)(x + b), (uint16_t)(y + i), color);
            }
        }
    }
}

/* ---------- status bar glyphs ---------- */

/* Phone-style WiFi fan: a dot plus three arcs, 24 x 18 px. Arcs are sampled
 * once per column and drawn 2 px thick - 1 px arcs vanish on a 1-bit panel. */
static void draw_wifi_glyph(uint16_t x, uint16_t y, uint8_t color)
{
    const uint16_t cx = (uint16_t)(x + 12);
    const uint16_t cy = (uint16_t)(y + 16);
    const uint8_t radii[3] = {5, 10, 15};
    for (int i = 0; i < 3; i++) {
        int r = radii[i];
        int span = (int)((float)r * 0.75f + 0.5f);
        for (int dx = -span; dx <= span; dx++) {
            int dy = (int)(sqrtf((float)(r * r - dx * dx)) + 0.5f);
            for (int t = 0; t < 2; t++) {
                rlcd_set_pixel((uint16_t)((int)cx + dx),
                               (uint16_t)((int)cy - dy + t), color);
            }
        }
    }
    rlcd_fill_rect((uint16_t)(cx - 1), (uint16_t)(cy - 1), 3, 3, color);
}

static void draw_wifi_status(uint16_t x, uint16_t y, bool connected)
{
    draw_wifi_glyph(x, y, RLCD_BLACK);
    if (connected) {
        return;
    }
    /* Crossed out like the phone status bar: erase a 1 px channel first, then
     * draw a 2 px bar inside it. Without the channel the bar welds itself to
     * the arcs and the glyph turns into a black smear at this size. */
    for (int off = -1; off <= 1; off++) {
        rlcd_draw_line((uint16_t)(x + 1 + off), (uint16_t)(y + 17),
                       (uint16_t)(x + 23 + off), (uint16_t)(y + 1), RLCD_WHITE);
    }
    for (int off = 0; off < 2; off++) {
        rlcd_draw_line((uint16_t)(x + 1 + off), (uint16_t)(y + 17),
                       (uint16_t)(x + 23 + off), (uint16_t)(y + 1), RLCD_BLACK);
    }
}

/* Battery: 20 x 11 body + cap, fill proportional to the percentage. */
static void draw_battery_glyph(uint16_t x, uint16_t y, uint8_t pct, bool valid)
{
    rlcd_draw_rect(x, y, 20, 11, RLCD_BLACK);
    rlcd_fill_rect((uint16_t)(x + 20), (uint16_t)(y + 3), 2, 5, RLCD_BLACK);
    if (!valid) {
        rlcd_draw_line((uint16_t)(x + 4), (uint16_t)(y + 8),
                       (uint16_t)(x + 10), (uint16_t)(y + 2), RLCD_BLACK);
        return;
    }
    if (pct > 100) {
        pct = 100;
    }
    uint16_t fill = (uint16_t)(16 * pct / 100);
    if (fill > 0) {
        rlcd_fill_rect((uint16_t)(x + 2), (uint16_t)(y + 2), fill, 7, RLCD_BLACK);
    }
}

/* Row 1: weather on the left, WiFi + battery on the right, both flush with
 * the column edges. Every field sits in a fixed slot so switching between
 * live data and "--" never makes the row jump. */
static void draw_status_bar(const pet_state_t *s)
{
    char buf[16];

    if (s->show_weather) {
        draw_weather_icon(s, 14, STATUS_Y);

        if (s->weather_valid) {
            snprintf(buf, sizeof(buf), "%d°C", s->temp_c);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        rlcd_draw_text_sz((uint16_t)(14 + 30), (uint16_t)(STATUS_Y + 2), buf,
                          RLCD_FONT_MD, RLCD_BLACK);

        draw_droplet((uint16_t)(14 + 78), (uint16_t)(STATUS_Y + 4), RLCD_BLACK);
        if (s->weather_valid) {
            snprintf(buf, sizeof(buf), "%d%%", s->humidity_pct);
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        rlcd_draw_text_sz((uint16_t)(14 + 89), (uint16_t)(STATUS_Y + 4), buf,
                          RLCD_FONT_SM, RLCD_BLACK);

    }

    /* right side: fixed WiFi slot, right aligned percentage, battery body */
    draw_wifi_status(298, STATUS_Y, s->wifi_connected);

    if (s->battery.valid) {
        snprintf(buf, sizeof(buf), "%d%%", s->battery.percent);
    } else {
        snprintf(buf, sizeof(buf), "--");
    }
    uint16_t w = rlcd_text_width_sz(buf, RLCD_FONT_SM);
    rlcd_draw_text_sz((uint16_t)(361 - w), (uint16_t)(STATUS_Y + 4), buf,
                      RLCD_FONT_SM, RLCD_BLACK);
    draw_battery_glyph(366, (uint16_t)(STATUS_Y + 5), s->battery.percent,
                       s->battery.valid);
}

/* ---------- helpers ---------- */

/* HH:MM at 6x with a custom colon: the 5x7 colon scaled 6x becomes a heavy
 * 12 x 24 bar and competes with the digits, so two 4 px dots are used. */
static uint16_t day_of_year(uint8_t year2, uint8_t mon, uint8_t day)
{
    static const uint8_t days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int y = 2000 + year2;
    bool leap = ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
    uint16_t total = day;
    for (uint8_t m = 1; m < mon && m <= 12; m++) {
        total += days[m - 1];
        if (m == 2 && leap) {
            total++;
        }
    }
    return total;
}

/* Zeller congruence -> 0=Sunday .. 6=Saturday. The PCF85063 keeps its own
 * weekday register, but it is only correct if whoever wrote the time filled it
 * in; after an NTP write it is right, after a manual RTC write it may not be.
 * Deriving it from the date means the printed weekday can never disagree with
 * the printed date. */
static uint8_t weekday_from_date(uint8_t year2, uint8_t mon, uint8_t day)
{
    int y = 2000 + year2;
    int m = mon;
    if (m < 3) {
        m += 12;
        y--;
    }
    int k = y % 100;
    int j = y / 100;
    int h = (day + (13 * (m + 1)) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
    return (uint8_t)(h == 0 ? 6 : h - 1);
}

/* Quote is chosen purely by calendar day (day-of-year), so it is stable all
 * day and rolls over automatically at midnight. No manual override. */
uint8_t pet_ui_quote_index(const pet_state_t *s)
{
    if (!s->time_valid || s->time.mon < 1 || s->time.mon > 12) {
        return 0;
    }
    return (uint8_t)(day_of_year(s->time.year, s->time.mon, s->time.day) %
                     PET_QUOTE_COUNT);
}

/* ---------- public UI ---------- */
void pet_ui_init(void)
{
    rlcd_clear(RLCD_WHITE);
    rlcd_flush();
}

#include "digits.h"
static void typeset(const pet_state_t *s,bool big,int x,int y) {
    int w=big?80:40,h=big?112:60,d=w/8;
    int a=s->time.hour,b=s->time.min;
    int digits[]={a/10,a%10,b/10,b%10};
    for(int i=0;i<4;i++){
        int k=s->time_valid && digits[i]<10?digits[i]:10;
        rlcd_draw_bitmap_1bpp(x+i*w+(i>=2?w/2:0),y,w,h,big?d80[k]:d40[k],RLCD_BLACK);
    }
    for(int j=1;j<=2;j++) rlcd_draw_disc(x+2*w+w/4,y+h*j/3,d/2,RLCD_BLACK);
    if(big && s->layout==PET_HOME_COVER && (s->clock_hide&2))return;
    char date[48];
    if(s->time_valid) snprintf(date,sizeof date,"%04d年%d月%d日",2000+s->time.year,s->time.mon,s->time.day);
    else snprintf(date,sizeof date,"%s",PET_DATE_UNKNOWN);
    int font=big?RLCD_FONT_LG:RLCD_FONT_MD;
    int width=rlcd_text_width_sz(date,font);
    rlcd_draw_text_sz(big?(400-width)/2:x+4,y+h+6,date,font,RLCD_BLACK);
    if(!big && s->time_valid){
        int wd=weekday_from_date(s->time.year,s->time.mon,s->time.day);
        snprintf(date,sizeof date,"%s%s",PET_WEEKDAY_PREFIX,PET_WEEKDAY_CN[wd]);
        rlcd_draw_text_sz(x+4,y+h+29,date,RLCD_FONT_MD,RLCD_BLACK);
    }
}
/* Compact month calendar: six stable rows, Monday first, highlighted today. */
static void calendar(const pet_state_t *s,int x,int y){
    if(!s->time_valid || s->time.mon<1 || s->time.mon>12 || s->time.day<1 || s->time.day>31)return;
    static const uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    static const char *week[]={"M","T","W","T","F","S","S"};
    int year=2000+s->time.year,m=s->time.mon;
    int count=days[m-1]+(m==2 && year%4==0 && (year%100!=0 || year%400==0));
    int offset=(weekday_from_date(s->time.year,m,1)+6)%7;
    rlcd_draw_line(x,y-5,x+181,y-5,RLCD_BLACK);
    for(int i=0;i<7;i++){
        int tx=x+i*26+13-rlcd_text_width_sz(week[i],RLCD_FONT_SM)/2;
        rlcd_draw_text_sz(tx,y,week[i],RLCD_FONT_SM,RLCD_BLACK);
    }
    for(int d=1;d<=count;d++){
        int i=offset+d-1,cx=x+i%7*26+13,cy=y+16+i/7*17;
        char num[12];snprintf(num,sizeof num,"%d",d);
        bool today=d==s->time.day;
        if(today)rlcd_fill_rect(cx-11,cy-1,22,16,RLCD_BLACK);
        rlcd_draw_text_sz(cx-rlcd_text_width_sz(num,RLCD_FONT_SM)/2,cy,num,RLCD_FONT_SM,today?RLCD_WHITE:RLCD_BLACK);
    }
}
/* Monochrome comic/visual-novel accents: no gray bitmap or extra frame RAM. */
static void sparkle(int x,int y,int r){
    rlcd_draw_line(x-r,y,x+r,y,RLCD_BLACK);
    rlcd_draw_line(x,y-r,x,y+r,RLCD_BLACK);
    rlcd_draw_line(x-2,y-2,x+2,y+2,RLCD_BLACK);
    rlcd_draw_line(x-2,y+2,x+2,y-2,RLCD_BLACK);
}
static void themed_home(const pet_state_t *s){
    unsigned id=s->layout;
    const uint8_t *art=s->art?s->art:(id==3?portrait0:id==4?portrait1:portrait2);
    draw_status_bar(s);
    rlcd_draw_line(14,35,386,35,RLCD_BLACK);
    if(id==3){ /* Manga panels: right illustration, left clock/calendar. */
        rlcd_draw_bitmap_1bpp(218,38,168,260,art,RLCD_BLACK);
        rlcd_draw_rect(216,38,176,260,RLCD_BLACK);
        rlcd_draw_rect(8,40,202,134,RLCD_BLACK);
        rlcd_fill_rect(9,41,200,17,RLCD_BLACK);
        rlcd_draw_text_sz(17,43,"MoeDesk / TIME",RLCD_FONT_SM,RLCD_WHITE);
        typeset(s,false,15,62);
        /* Keep the weekday clear of the lower border. */
        rlcd_draw_rect(8,176,202,120,RLCD_BLACK);
        calendar(s,18,181);
    }else if(id==4){ /* Visual novel: wide story box across the bottom. */
        rlcd_draw_bitmap_1bpp(8,39,168,260,art,RLCD_BLACK);
        rlcd_draw_rect(188,47,204,173,RLCD_BLACK);
        rlcd_draw_rect(192,51,196,165,RLCD_BLACK);
        rlcd_draw_text_sz(202,59,"MoeDesk",RLCD_FONT_SM,RLCD_BLACK);
        sparkle(372,66,7);
        typeset(s,false,199,80);
        rlcd_fill_rect(0,228,400,72,RLCD_WHITE);
        rlcd_draw_rect(12,228,376,62,RLCD_BLACK);
        rlcd_draw_rect(16,232,368,54,RLCD_BLACK);
        rlcd_fill_rect(24,222,93,17,RLCD_BLACK);
        rlcd_draw_text_sz(30,224,"MoeDesk",RLCD_FONT_SM,RLCD_WHITE);
        rlcd_draw_text_sz(28,252,"今天也请多关照",RLCD_FONT_LG,RLCD_BLACK);
        sparkle(370,260,6);
    }else{ /* Polaroid / starlight note: clean open white space. */
        rlcd_draw_rect(198,48,194,209,RLCD_BLACK);
        rlcd_draw_bitmap_1bpp(199,49,192,188,art,RLCD_BLACK);
        rlcd_draw_line(199,238,390,238,RLCD_BLACK);
        rlcd_draw_text_sz(206,242,"MoeDesk",RLCD_FONT_SM,RLCD_BLACK);
        sparkle(374,246,5);
        sparkle(34,57,8);sparkle(176,56,5);
        typeset(s,false,9,72);
        rlcd_draw_rect(10,191,180,65,RLCD_BLACK);
        rlcd_draw_text_sz(19,199,"WEEK",RLCD_FONT_SM,RLCD_BLACK);
        static const char *days[]={"M","T","W","T","F","S","S"};
        int today=s->time_valid?(weekday_from_date(s->time.year,s->time.mon,s->time.day)+6)%7:-1;
        for(int i=0;i<7;i++){int x=17+i*24;rlcd_draw_rect(x,218,22,24,RLCD_BLACK);if(i==today)rlcd_fill_rect(x,218,22,24,RLCD_BLACK);rlcd_draw_text_sz(x+(22-rlcd_text_width_sz(days[i],RLCD_FONT_SM))/2,224,days[i],RLCD_FONT_SM,i==today?RLCD_WHITE:RLCD_BLACK);}
        rlcd_draw_line(12,273,388,273,RLCD_BLACK);
        rlcd_draw_text_sz(12,280,"MoeDesk",RLCD_FONT_SM,RLCD_BLACK);
        sparkle(381,284,5);
    }
}
/* Optional SD wallpaper mode. Keep the source immutable for minute updates. */
static int tile_axis(uint32_t v,int limit,bool vertical){
    int n=vertical?(v-1)/512:(v-1)%512;
    return n>limit?limit:n;
}
static void wallpaper_clock(const pet_state_t *s){
    int pos=(s->overlay-1)%4;
    bool large=s->overlay>4;
    int w=large?40:24,h=large?60:38;
    int width=4*w+w/2+16,height=h+10;
    int x=(pos&1)?390-width:10,y=(pos&2)?290-height:10;
    rlcd_draw_bitmap_1bpp(0,0,400,300,s->art,RLCD_BLACK);
    if(s->tiles[0]){
        x=tile_axis(s->tiles[0],400-width,false);
        y=tile_axis(s->tiles[0],300-height,true);
        for(int i=1;i<=2;i++)if(s->tiles[i]){
            int w2=i==1?80:64;
            int u=tile_axis(s->tiles[i],400-w2,false),v=tile_axis(s->tiles[i],268,true);
            rlcd_fill_rect(u,v,w2,32,RLCD_WHITE);
            if(i==1){
                char date[16]="--/--";
                if(s->time_valid)snprintf(date,sizeof date,"%02u/%02u",(unsigned)s->time.mon%100,(unsigned)s->time.day%100);
                rlcd_draw_text_sz(u+9,v+6,date,RLCD_FONT_MD,RLCD_BLACK);
            }else{
                draw_wifi_status(u+5,v+4,s->wifi_connected);
                draw_battery_glyph(u+36,v+9,s->battery.percent,s->battery.valid);
            }
        }
    }
    rlcd_fill_rect(x,y,width,height,RLCD_WHITE);
    rlcd_draw_rect(x+2,y+2,width-4,height-4,RLCD_BLACK);
    int a=s->time.hour,b=s->time.min,d[]={a/10,a%10,b/10,b%10};
    for(int i=0;i<4;i++){
        int k=s->time_valid&&d[i]<10?d[i]:10;
        rlcd_draw_bitmap_1bpp(x+8+i*w+(i>=2?w/2:0),y+5,w,h,large?d40[k]:d24[k],RLCD_BLACK);
    }
    for(int j=1;j<=2;j++)rlcd_draw_disc(x+8+2*w+w/4,y+5+h*j/3,2,RLCD_BLACK);
}
static void cover_home(const pet_state_t *s){
    if(s->overlay && s->art){wallpaper_clock(s);return;}
    unsigned mask=s->clock_hide;
    if(!(mask&1)){
        draw_status_bar(s);
        rlcd_draw_line(14,37,385,37,RLCD_BLACK);
    }
    int y=51+(mask&2?32:0)+(mask&4?26:0)-(mask&1?15:0);
    typeset(s,true,20,y);
    if(s->time_valid && !(mask&2)){
        char day[24];
        snprintf(day,sizeof day,"星期%s",PET_WEEKDAY_CN[weekday_from_date(s->time.year,s->time.mon,s->time.day)]);
        rlcd_draw_text_sz(200-rlcd_text_width_sz(day,RLCD_FONT_MD)/2,y+157,day,RLCD_FONT_MD,RLCD_BLACK);
    }
    if(mask&4)return;
    const char *name=s->character_name[0]?s->character_name:PET_CHARACTER_NAME;
    int x=200-rlcd_text_width_sz(name,RLCD_FONT_LG)/2;
    rlcd_draw_line(32,262,x-28,262,RLCD_BLACK);
    rlcd_draw_line(428-x,262,367,262,RLCD_BLACK);
    sparkle(x-16,262,6);sparkle(416-x,262,6);
    rlcd_draw_text_sz(x,250,name,RLCD_FONT_LG,RLCD_BLACK);
}

void pet_ui_draw(const pet_state_t *s,const char *legacy_quote) {
    (void)legacy_quote;
    if(!s)return;
    if(s->layout==PET_HOME_COVER){rlcd_clear(RLCD_WHITE);cover_home(s);rlcd_flush();return;}
    if(s->layout>=3 && s->layout<PET_HOME_LAYOUTS){rlcd_clear(RLCD_WHITE);themed_home(s);rlcd_flush();return;}
    bool cover=s->layout==2,left=s->layout==1;
    int x=left?197:18,w=cover?192:168,h=cover?188:260,ax=left?0:400-w;
    rlcd_clear(RLCD_WHITE);
    draw_status_bar(s);
    rlcd_draw_line(14,35,386,35,RLCD_BLACK);
    const uint8_t *art=s->art?s->art:(cover?portrait2:(left?portrait1:portrait0));
    rlcd_draw_bitmap_1bpp(ax,cover?70:40,w,h,art,RLCD_BLACK);
    typeset(s,false,x,cover?76:47);
    if(!cover)calendar(s,x,166);
    else {
        rlcd_draw_line(18,263,382,263,RLCD_BLACK);
        const char *label="MoeDesk";
        rlcd_draw_text_sz(18,275,label,RLCD_FONT_MD,RLCD_BLACK);
    }
    rlcd_flush();
}
static void right_text(int right,int y,const char *text,int font){
    rlcd_draw_text_sz(right-rlcd_text_width_sz(text,font),y,text,font,RLCD_BLACK);
}
static void center_text(int cx,int y,const char *text,int font){
    rlcd_draw_text_sz(cx-rlcd_text_width_sz(text,font)/2,y,text,font,RLCD_BLACK);
}
static void clock_text(const pet_state_t *s,char out[8]){
    if(s->time_valid)snprintf(out,8,"%02u:%02u",(unsigned)s->time.hour%100,(unsigned)s->time.min%100);
    else strcpy(out,"--:--");
}
void pet_ui_draw_clock(const pet_state_t *s) {
    rlcd_clear(RLCD_WHITE);
    draw_status_bar(s);
    rlcd_draw_line(14,35,386,35,RLCD_BLACK);
    pet_state_t clock=*s;clock.clock_hide=0;
    typeset(&clock,true,20,57);
    int today=s->time_valid?(weekday_from_date(s->time.year,s->time.mon,s->time.day)+6)%7:-1;
    for(int i=0;i<7;i++){
        int cx=50+50*i;
        const char *day=PET_WEEKDAY_CN[(i+1)%7];
        if(i==today)rlcd_fill_rect(cx-18,232,36,30,RLCD_BLACK);
        rlcd_draw_text_sz(cx-8,239,day,RLCD_FONT_MD,i==today?RLCD_WHITE:RLCD_BLACK);
        if(i<6)rlcd_draw_line(cx+25,243,cx+25,250,RLCD_BLACK);
    }
    rlcd_flush();
}

/* All information pages reserve y=40..263 for the payload. Keep the
 * 400x224 lyric packet opaque, including legacy clients' edge pixels. */
static void page_header(const pet_state_t *s,const char *title,const char *caption){
    rlcd_clear(RLCD_WHITE);
    pet_state_t status=*s;status.show_weather=false;
    draw_status_bar(&status);
    rlcd_fill_rect(14,13,4,16,RLCD_BLACK);
    rlcd_draw_text_sz(26,13,title,RLCD_FONT_MD,RLCD_BLACK);
    rlcd_draw_text_sz(103,16,caption,RLCD_FONT_SM,RLCD_BLACK);
    rlcd_draw_line(14,37,385,37,RLCD_BLACK);
}
static void page_footer(const pet_state_t *s,const char *label){
    char time[8];clock_text(s,time);
    rlcd_draw_line(14,268,385,268,RLCD_BLACK);
    rlcd_draw_text_sz(15,277,label,RLCD_FONT_SM,RLCD_BLACK);
    right_text(385,275,time,RLCD_FONT_MD);
}
static void empty_page(const char *title,const char *first,const char *second){
    rlcd_draw_bitmap_1bpp(12,60,192,188,portrait2,RLCD_BLACK);
    rlcd_draw_text_sz(219,94,title,RLCD_FONT_LG,RLCD_BLACK);
    rlcd_fill_rect(220,131,32,2,RLCD_BLACK);
    rlcd_draw_text_sz(220,149,first,RLCD_FONT_MD,RLCD_BLACK);
    rlcd_draw_text_sz(220,175,second,RLCD_FONT_MD,RLCD_BLACK);
}
void pet_ui_draw_lyrics(const pet_state_t *s,lyric_mode_t mode,const uint8_t *bits){
    page_header(s,"桌面歌词","LYRICS");
    if(mode!=LYRIC_WAITING && bits)rlcd_draw_bitmap_1bpp(0,40,LYRIC_W,LYRIC_H,bits,RLCD_BLACK);
    else{
        mode=LYRIC_WAITING;
        empty_page("等待播放","启动 MoeDesk Agent","或在网页导入 LRC");
    }
    page_footer(s,mode==LYRIC_PLAYING?"播放中   /   PLAYING":mode==LYRIC_PAUSED?"已暂停   /   PAUSED":"等待连接   /   WAITING");
    rlcd_flush();
}

/* Single pass over UTF-8, using the exact glyph advances from the panel.
 * For wrapped text only the last visible row may end in an ellipsis. */
static const char *row_text(int x,int y,const char *text,int font,int width,bool last){
    char line[DAILY_REASON_BYTES+4]={0};
    int total=0,n=0,cut=0;
    const int ellipsis=rlcd_text_width_sz("…",font);
    while(*text&&n+4<DAILY_REASON_BYTES){
        unsigned char c=*text;
        int k=c<128?1:c<224?2:c<240?3:4;
        char glyph[5]={0};
        for(int i=0;i<k;i++){
            if(!text[i]){k=i;break;}
            glyph[i]=text[i];
        }
        int w=rlcd_text_width_sz(glyph,font);
        if(total+w>width)break;
        total+=w;memcpy(line+n,glyph,k);n+=k;text+=k;
        if(total+ellipsis<=width)cut=n;
    }
    if(last&&*text)strcpy(line+cut,"…");
    rlcd_draw_text_sz(x,y,line,font,RLCD_BLACK);
    return text;
}
static void badge(int x,int y,const char *label){
    int w=rlcd_text_width_sz(label,RLCD_FONT_SM)+12;
    rlcd_fill_rect(x,y,w,18,RLCD_BLACK);
    rlcd_draw_text_sz(x+6,y+3,label,RLCD_FONT_SM,RLCD_WHITE);
}
void pet_ui_draw_daily(const pet_state_t *s,const daily_view_t *d){
    page_header(s,"每日精选","DAILY");
    unsigned count=d->item_count;
    bool active=d->config.enabled && d->date && count && count<=DAILY_MAX_ITEMS;
    if(active){
        for(unsigned i=0;i<count;i++){
            const daily_item_t *row=&d->items[i];
            const char *label=daily_type_label(row->type);
            if(count==1){
                badge(16,61,label);
                const char *more=row_text(16,94,row->title,RLCD_FONT_LG,368,false);
                if(*more)row_text(16,125,more,RLCD_FONT_LG,368,true);
                rlcd_fill_rect(16,167,36,2,RLCD_BLACK);
                more=row_text(16,187,row->reason,RLCD_FONT_MD,368,false);
                if(*more)row_text(16,213,more,RLCD_FONT_MD,368,true);
            }else{
                bool dense=count>=4;
                int y=dense?43+i*45:52+i*75;
                int w=rlcd_text_width_sz(label,RLCD_FONT_SM)+12;
                badge(384-w,y+(dense?0:3),label);
                row_text(16,y,row->title,dense?RLCD_FONT_MD:RLCD_FONT_LG,356-w,true);
                row_text(16,y+(dense?22:34),row->reason,dense?RLCD_FONT_SM:RLCD_FONT_MD,368,true);
                if(i+1<count)rlcd_draw_line(16,y+(dense?39:62),383,y+(dense?39:62),RLCD_BLACK);
            }
        }
    }else if(!d->config.enabled)empty_page("已关闭","可在控制台开启","每日精选");
    else if(d->busy)empty_page("生成中","正在更新内容","请稍候");
    else empty_page("暂无内容","请在控制台更新","或导入离线内容");
    char label[48];
    if(active)snprintf(label,sizeof label,"%04lu-%02lu-%02lu    /    %u 条",
        (unsigned long)d->date/10000,(unsigned long)d->date/100%100,(unsigned long)d->date%100,count);
    else strcpy(label,d->config.enabled?"暂无缓存":"已关闭");
    page_footer(s,d->busy?"正在更新":label);
    rlcd_flush();
}
void pet_ui_draw_wallpaper(const uint8_t *bits){
    rlcd_clear(RLCD_WHITE);
    if(bits)rlcd_draw_bitmap_1bpp(0,0,400,300,bits,RLCD_BLACK);
    else{
        rlcd_draw_rect(14,14,372,272,RLCD_BLACK);
        center_text(200,60,"MoeDesk   /   WALLPAPER",RLCD_FONT_SM);
        sparkle(200,97,8);
        center_text(200,125,"壁纸尚未就绪",RLCD_FONT_LG);
        center_text(200,173,"请在控制台选择 SD 卡壁纸",RLCD_FONT_MD);
        rlcd_draw_line(170,225,230,225,RLCD_BLACK);
    }
    rlcd_flush();
}

static void work_view(const pet_state_t *s,const office_config_t *c){
    unsigned total=0,done=0;
    for(unsigned i=0;i<OFFICE_TASKS;i++){
        if(c->tasks[i][0]){total++;if(c->done&(1u<<i))done++;}
    }
    if(!total)empty_page("暂无待办","请在控制台添加","今日工作");
    else{
        char text[32];
        snprintf(text,sizeof text,"%u / %u",done,total);
        rlcd_draw_text_sz(16,50,text,RLCD_FONT_LG,RLCD_BLACK);
        rlcd_draw_text_sz(85,56,"已完成",RLCD_FONT_MD,RLCD_BLACK);
        rlcd_draw_rect(152,57,232,10,RLCD_BLACK);
        if(done)rlcd_fill_rect(154,59,228*done/total,6,RLCD_BLACK);
        unsigned index=0;
        for(unsigned i=0;i<OFFICE_TASKS;i++){
            if(!c->tasks[i][0])continue;
            int y=88+index++*34;
            bool checked=(c->done&(1u<<i))!=0;
            rlcd_draw_rect(16,y,16,16,RLCD_BLACK);
            if(checked){
                rlcd_fill_rect(16,y,16,16,RLCD_BLACK);
                for(int j=0;j<2;j++){
                    rlcd_draw_line(19,y+7+j,22,y+10+j,RLCD_WHITE);
                    rlcd_draw_line(22,y+10+j,28,y+4+j,RLCD_WHITE);
                }
            }
            row_text(44,y,c->tasks[i],RLCD_FONT_MD,340,true);
        }
    }
    rlcd_draw_line(14,268,385,268,RLCD_BLACK);
    badge(15,274,"会议");
    char time[8];clock_text(s,time);
    right_text(385,275,time,RLCD_FONT_MD);
    row_text(60,275,c->meeting[0]?c->meeting:"暂无安排",RLCD_FONT_MD,264,true);
}
static void probe_row(int y,const char *name,int ms,int loss){
    char value[24];
    rlcd_draw_text_sz(16,y+4,name,RLCD_FONT_MD,RLCD_BLACK);
    if(loss<0){
        right_text(256,y+4,"未配置",RLCD_FONT_MD);
        right_text(384,y+4,"--",RLCD_FONT_MD);
    }else{
        if(loss==100)right_text(256,y+4,"无响应",RLCD_FONT_MD);
        else{
            snprintf(value,sizeof value,"%d ms",ms);
            right_text(256,y,value,RLCD_FONT_LG);
        }
        snprintf(value,sizeof value,"%d%%",loss);
        if(loss>0){
            int width=rlcd_text_width_sz(value,RLCD_FONT_LG);
            rlcd_fill_rect(378-width,y-3,width+8,30,RLCD_BLACK);
            rlcd_draw_text_sz(382-width,y,value,RLCD_FONT_LG,RLCD_WHITE);
        }else right_text(384,y,value,RLCD_FONT_LG);
    }
}
static void network_view(const office_metrics_t *m){
    rlcd_draw_text_sz(16,53,"目标",RLCD_FONT_SM,RLCD_BLACK);
    right_text(256,53,"延迟",RLCD_FONT_SM);
    right_text(384,53,"丢包",RLCD_FONT_SM);
    rlcd_draw_line(16,74,383,74,RLCD_BLACK);
    probe_row(90,"网关",m->gateway_ms,m->gateway_loss);
    probe_row(147,"指定服务器",m->server_ms,m->server_loss);
    rlcd_draw_line(16,191,383,191,RLCD_BLACK);
    rlcd_draw_text_sz(16,219,"DNS 解析",RLCD_FONT_MD,RLCD_BLACK);
    const char *dns=m->dns<0?"未配置":m->dns?"正常":"失败";
    if(m->dns==0){
        rlcd_fill_rect(330,212,56,30,RLCD_BLACK);
        rlcd_draw_text_sz(334,215,dns,RLCD_FONT_LG,RLCD_WHITE);
    }else right_text(384,215,dns,RLCD_FONT_LG);
}
static void gauge(int y,const char *label,int value){
    char text[16];
    rlcd_draw_text_sz(16,y+4,label,RLCD_FONT_MD,RLCD_BLACK);
    if(value<0)strcpy(text,"--");else snprintf(text,sizeof text,"%d%%",value);
    right_text(384,y,text,RLCD_FONT_LG);
    if(value<0){
        for(int x=86;x<306;x+=8)rlcd_draw_line(x,y+12,x+3,y+12,RLCD_BLACK);
        return;
    }
    rlcd_draw_rect(86,y+6,220,12,RLCD_BLACK);
    int width=216*(value>100?100:value)/100;
    if(width)rlcd_fill_rect(88,y+8,width,8,RLCD_BLACK);
}
static void rate(int x,const char *label,int value,bool upload){
    char text[20];
    int y=upload?204:216;
    rlcd_draw_line(x+6,204,x+6,216,RLCD_BLACK);
    rlcd_draw_line(x+1,210,x+6,y,RLCD_BLACK);
    rlcd_draw_line(x+11,210,x+6,y,RLCD_BLACK);
    rlcd_draw_text_sz(x+19,203,label,RLCD_FONT_SM,RLCD_BLACK);
    if(value<0)strcpy(text,"--");
    else snprintf(text,sizeof text,"%d",value);
    rlcd_draw_text_sz(x,226,text,RLCD_FONT_LG,RLCD_BLACK);
}
void pet_ui_draw_office(unsigned page,const pet_state_t *s,const office_view_t *v){
    if(page==5){
        page_header(s,"今日工作","WORK");
        work_view(s,&v->config);
    }else{
        page_header(s,page==6?"网络监控":"电脑性能",page==6?"NETWORK":"SYSTEM");
        if(!v->fresh)empty_page("等待连接","请启动电脑端","MoeDesk Agent");
        else if(page==6)network_view(&v->metrics);
        else{
            gauge(54,"CPU",v->metrics.cpu);
            gauge(101,"内存",v->metrics.ram);
            gauge(148,"系统盘",v->metrics.disk);
            rlcd_draw_line(16,188,383,188,RLCD_BLACK);
            rlcd_draw_line(199,202,199,251,RLCD_BLACK);
            rate(16,"下载   KiB/s",v->metrics.rx,false);
            rate(218,"上传   KiB/s",v->metrics.tx,true);
        }
        page_footer(s,v->fresh?"电脑端实时采集":"监控离线");
    }
    rlcd_flush();
}
