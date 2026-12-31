#pragma once
#include "pet_lyrics.h"
#include "pet_daily.h"
#include "pet_office.h"

#include <stdbool.h>
#include <stdint.h>
#include "pet_rtc.h"
#include "pet_battery.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    pet_time_t time;
    bool time_valid;
    int temp_c;
    int humidity_pct;
    int wmo;
    bool weather_valid;
    bool wifi_connected;
    pet_battery_t battery;
    uint8_t layout;
    uint8_t overlay; /* 0 classic, 1-4 compact, 5-8 large */
    uint32_t tiles[3]; /* 0 hidden or 1+x+512*y */
    uint8_t clock_hide; /* G only: status=1, calendar=2, name=4 */
    char character_name[33];
    const uint8_t *art;
    bool show_weather;          /* display setting from the web console  */
} pet_state_t;

void pet_ui_init(void);

/* Index into the quote list for the date in `s` (0 when the clock is unset). */
uint8_t pet_ui_quote_index(const pet_state_t *s);

/* P6 home. Legacy parameter ignored to preserve source compatibility. */
void pet_ui_draw(const pet_state_t *s, const char *quote);

void pet_ui_draw_daily(const pet_state_t *s,const daily_view_t *daily);
void pet_ui_draw_office(unsigned page,const pet_state_t *s,const office_view_t *v);
void pet_ui_draw_wallpaper(const uint8_t *bits);
void pet_ui_draw_clock(const pet_state_t *s);
void pet_ui_draw_lyrics(const pet_state_t *s,lyric_mode_t mode,const uint8_t *bits);
#ifdef __cplusplus
}
#endif
