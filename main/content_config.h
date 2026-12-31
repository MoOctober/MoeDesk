#pragma once

/*
 * Text shown on the home screen.
 *  - PET_QUOTES: one quote per day, chosen by day-of-year so it is stable
 *    within a day and changes automatically at midnight.
 *  - Format: "content line 1|content line 2|author". The author is always the
 *    last field and already carries a leading em dash, so the UI can simply
 *    render it in the small font, right aligned.
 *  - Keep every content line <= 9 characters: the body is drawn with the
 *    24 px font inside the 232 px wide right-hand column. These strings are
 *    the defaults; the device web console can replace them at runtime and
 *    enforces the same limits (see main/pet_settings.c).
 *
 * AFTER EDITING ANY CHINESE TEXT, re-run:
 *   python tools/gen_cjk_font.py main/content_config.h components/rlcd/cjk_font.h \
 *       --font C:/Windows/Fonts/msyh.ttc
 * then rebuild the firmware.
 */

#define PET_QUOTE_TITLE "今日语录"
#define PET_DATE_UNKNOWN "日期未知"
#define PET_WEEKDAY_PREFIX "星期"
#define PET_QUOTE_COUNT 7

/* Glyphs the UI renders outside the quote strings (year/month/day/星期).
 * Not used by C code - it only feeds tools/gen_cjk_font.py, which rasterizes
 * every character found between double quotes in this file. */
#define PET_GLYPH_SEED "年月日星期四一二三四五六湿度糸乃"

static const char *const PET_QUOTES[PET_QUOTE_COUNT] = {
    "千里之行|始于足下|— 老子",              /* 《道德经》第六十四章 */
    "世上无难事|只要肯登攀|— 毛泽东",        /* 《水调歌头·重上井冈山》1965 */
    "天行健|君子以自强不息|— 周易",          /* 《周易·乾·象传》 */
    "己所不欲|勿施于人|— 孔子",              /* 《论语·颜渊》 */
    "路漫漫其修远兮|吾将上下而求索|— 屈原",  /* 《离骚》 */
    "海内存知己|天涯若比邻|— 王勃",          /* 《送杜少府之任蜀州》 */
    "长风破浪会有时|直挂云帆济沧海|— 李白",  /* 《行路难·其一》 */
};

/* PCF85063 weekday: 0=Sunday .. 6=Saturday */
static const char *const PET_WEEKDAY_CN[7] = {
    "日", "一", "二", "三", "四", "五", "六"
};

#define PET_CHARACTER_NAME "四糸乃"
