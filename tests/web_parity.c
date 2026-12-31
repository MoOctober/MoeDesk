#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rlcd.h"
#include "rlcd.c"
#include "pet_ui.h"
#include "content_config.h"
#include "pet_ui.c"
#define FIELD_COUNT 16
static const char *const QUOTES[] = {
    NULL, "路漫漫其修远兮|吾将上下而求索|— 屈原", "早安", "世界这么大|去看看|— 佚名"
};

static int pick(int value, int count)
{
    return (value >= 0 && value < count) ? value : 0;
}

static int ink(int x, int y)
{
    /* Inverse of the panel packing in rlcd_set_pixel; a cleared bit is ink. */
    const uint16_t inv_y = (uint16_t)(RLCD_HEIGHT - 1 - y);
    const uint32_t index = (uint32_t)(x / 2) * (RLCD_HEIGHT / 4) + (inv_y / 4);
    const uint8_t bit = (uint8_t)(7 - ((inv_y % 4) * 2 + (x % 2)));
    return (s_fb[index] & (uint8_t)(1U << bit)) == 0;
}

int main(int argc,char **argv)
{
    int v[FIELD_COUNT];

    /* The hardware init never runs on the PC: hand the driver a framebuffer. */
    s_fb_len = (size_t)(RLCD_WIDTH * RLCD_HEIGHT / 8);
    s_fb = (uint8_t *)calloc(1, s_fb_len);
    if (s_fb == NULL) {
        return 1;
    }

    for (;;) {
        for (int i = 0; i < FIELD_COUNT; i++) {
            if (scanf("%d", &v[i]) != 1) {
                free(s_fb);return 0;
            }
        }

        pet_state_t s;
        memset(&s, 0, sizeof(s));
        s.time_valid = v[1] != 0;
        s.time.year = (uint8_t)v[2];
        s.time.mon = (uint8_t)v[3];
        s.time.day = (uint8_t)v[4];
        s.time.hour = (uint8_t)v[5];
        s.time.min = (uint8_t)v[6];
        s.weather_valid = v[7] != 0;
        s.wmo = v[8];
        s.temp_c = v[9];
        s.humidity_pct = v[10];
        s.wifi_connected = v[11] != 0;
        s.battery.valid = v[12] != 0;
        s.battery.percent = (uint8_t)v[13];
        s.show_weather = v[14] != 0;

        const char *quote = QUOTES[pick(v[15], 4)];

        s.layout=v[0]>=11?3+(v[0]-11)%3:v[0]%3;
        static uint8_t sample[5460];
        if((v[0]>=3 && v[0]<6)||(v[0]>=14&&v[0]<17)){for(int j=0;j<5460;j++) sample[j]=j*37; s.art=sample;}
        if(v[0]==20){
            s.layout=PET_HOME_COVER;s.clock_hide=v[15]&7;
            pet_ui_draw(&s,NULL);
        }else if(v[0]==21||v[0]==22){
            static uint8_t pattern[15000];
            for(int j=0;j<15000;j++)pattern[j]=(uint8_t)(j*31);
            pet_ui_draw_wallpaper(v[0]==21?NULL:pattern);
        }else if(v[0]==24){
            static uint8_t pattern[15000];
            for(int j=0;j<15000;j++)pattern[j]=(uint8_t)(j*31);
            s.layout=6;s.overlay=1+(v[15]%8);s.art=v[15]<8?pattern:NULL;
            if(v[15]>=16){s.art=pattern;s.tiles[0]=153488;s.tiles[1]=1;s.tiles[2]=336+1;}
            pet_ui_draw(&s,NULL);
        }else if(v[0]==23){
            static uint8_t card[LYRIC_BYTES];
            if(argc!=2)return 2;
            FILE *fp=fopen(argv[1],"rb");
            if(!fp||fread(card,1,sizeof card,fp)!=sizeof card||fgetc(fp)!=EOF)return 3;
            fclose(fp);
            pet_ui_draw_lyrics(&s,LYRIC_PLAYING,card);
        }else if (v[0]<6 || (v[0]>=11&&v[0]<17)) {
            pet_ui_draw(&s, quote != NULL ? quote : PET_QUOTES[pet_ui_quote_index(&s)]);
        } else if(v[0]==6)pet_ui_draw_clock(&s);
        else if(v[0]==10){
            daily_view_t d={.config={.enabled=v[15]!=0},.date=v[15]>=2?20261223:0,.busy=v[15]==1,.item_count=v[15]<2?0:v[15]==2?1:v[15]==3?3:5,
                .items={{"葬送的芙莉莲","温柔奇幻的旅途",DAILY_ANIME},{"花譜","日系音楽 ヨルシカ",DAILY_MUSIC},{"薄荷与夏日","日常细腻。\U0001F600",DAILY_TRIVIA},{"小森林","自然日常",DAILY_MOVIE},{"冬日来信","静かな午後",DAILY_ANIME}}};
            if(v[15]==4)strcpy(d.items[2].reason,"日常的季节变化");
            if(v[15]==5){
                d.item_count=3;d.date=20261230;
                d.items[0]=(daily_item_t){"夏目友人帐","温柔的妖怪故事，适合午休时看一集。",DAILY_ANIME};
                d.items[1]=(daily_item_t){"钢琴与冬日","给下午的工作留一点安静的时间。",DAILY_MUSIC};
                d.items[2]=(daily_item_t){"雪花为什么有六个角","冰晶的结构决定了雪花的基本形状。",DAILY_TRIVIA};
            }
            pet_ui_draw_daily(&s,&d);
        }
        else if(v[0]>=17){
            office_view_t ov={.fresh=v[15]!=0,.metrics={.cpu=28,.ram=64,.disk=v[15]==1?-1:71,.rx=128,.tx=32,.gateway_ms=2,.gateway_loss=0,.server_ms=-1,.server_loss=v[15]==2?100:-1,.dns=v[15]%3-1}};
            strcpy(ov.config.tasks[0],"检查网络");strcpy(ov.config.tasks[1],"更新记录");ov.config.done=1;strcpy(ov.config.meeting,"今日会议");
            if(v[15]==3){
                ov.metrics=(office_metrics_t){.cpu=100,.ram=0,.disk=-1,.rx=10000000,.tx=-1,
                    .gateway_ms=60000,.gateway_loss=99,.server_ms=-1,.server_loss=100,.dns=0};
                strcpy(ov.config.tasks[1],"下午的网络变更前需要检查所有办公设备的接入情况");
                strcpy(ov.config.tasks[2],"备份");
                strcpy(ov.config.tasks[3],"更新");
                strcpy(ov.config.tasks[4],"整理");
                strcpy(ov.config.meeting,ov.config.tasks[1]);
                ov.config.done=21;
            }else if(v[15]==4){
                memset(&ov.config,0,sizeof ov.config);
            }else if(v[15]==5){
                ov.metrics=(office_metrics_t){.cpu=28,.ram=64,.disk=71,.rx=1480,.tx=86,
                    .gateway_ms=2,.gateway_loss=0,.server_ms=18,.server_loss=0,.dns=1};
                strcpy(ov.config.tasks[0],"检查核心交换机日志");
                strcpy(ov.config.tasks[1],"备份网关配置");
                strcpy(ov.config.tasks[3],"更新工位网络记录");
                strcpy(ov.config.tasks[4],"整理本周变更清单");
                ov.config.done=3;strcpy(ov.config.meeting,"14:30  项目进度同步");
            }
            pet_ui_draw_office(v[0]-12,&s,&ov);
        }
        else {
            static uint8_t bits[LYRIC_BYTES];
            for(int j=0;j<LYRIC_BYTES;j++)bits[j]=(uint8_t)(j*17+v[15]);
            pet_ui_draw_lyrics(&s,v[0]==7?LYRIC_WAITING:v[0]==8?LYRIC_PLAYING:LYRIC_PAUSED,bits);
        }
        for (int y = 0; y < RLCD_HEIGHT; y++) {
            for (int xb = 0; xb < RLCD_WIDTH / 8; xb++) {
                int b = 0;
                for (int k = 0; k < 8; k++) {
                    b = (b << 1) | ink(xb * 8 + k, y);
                }
                printf("%02X", b);
            }
        }
        printf("\n");
    }
}
