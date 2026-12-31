#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "pet_rtc.h"
#define DAILY_MAX_ITEMS 5
#define DAILY_TYPE_COUNT 8
#define DAILY_PREF_BYTES 241
#define DAILY_CUSTOM_BYTES 121
#define DAILY_TITLE_BYTES 100
#define DAILY_REASON_BYTES 145
#define DAILY_DEFAULT_MASK 3u
#define DAILY_ALLOWED_MASK 0xDBu
typedef enum {
    DAILY_ANIME=0, DAILY_MUSIC, DAILY_LIGHT_NOVEL, DAILY_MOVIE,
    DAILY_TRIVIA, DAILY_JAPANESE, DAILY_TECH, DAILY_CUSTOM
} daily_type_t;
static inline const char *daily_type_id(unsigned i){
    static const char *const ids[]={"anime","music","light_novel","movie","trivia","japanese","tech","custom"};
    return i<DAILY_TYPE_COUNT?ids[i]:"";
}
static inline const char *daily_type_label(unsigned i){
    static const char *const labels[]={"动漫","音乐","轻小说","电影","冷知识","日语学习","科技资讯","自定义"};
    return i<DAILY_TYPE_COUNT?labels[i]:"其他";
}
static inline bool daily_count_valid(unsigned n){return n==1||n==3||n==5;}
typedef struct {
    uint8_t enabled;
    uint8_t mode; /* 0 AI, 1 SD, 2 auto */
    uint16_t minute;
    char preference[DAILY_PREF_BYTES];
    uint8_t categories; /* bitmask, daily_type_t */
    uint8_t count; /* total recommendations, 1/3/5 */
    char custom_topic[DAILY_CUSTOM_BYTES];
} daily_config_t;
typedef struct {
    char title[DAILY_TITLE_BYTES];
    char reason[DAILY_REASON_BYTES];
    uint8_t type;
} daily_item_t;
typedef struct {
    daily_config_t config;
    uint32_t date,attempt_date,tokens;
    uint8_t item_count; /* stored batch count, independent of next config */
    daily_item_t items[DAILY_MAX_ITEMS];
    bool busy;
    uint32_t revision;
    char message[128];
} daily_view_t;
static inline uint32_t daily_date(const pet_time_t *t) {
    if(t->mon<1||t->mon>12||t->day<1||t->day>31||t->hour>23||t->min>59)return 0;
    return (2000u+t->year)*10000u+t->mon*100u+t->day;
}
static inline bool daily_due(bool enabled,uint32_t today,unsigned now,unsigned minute,uint32_t attempted,uint32_t cached) {
    return enabled&&today&&now>=minute&&today>attempted&&today>cached;
}
esp_err_t pet_daily_start(void);
void pet_daily_get(daily_view_t *out);
esp_err_t pet_daily_configure(const daily_config_t *config);
esp_err_t pet_daily_refresh(void);
uint32_t pet_daily_offline_size(void);
