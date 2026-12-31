#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Logical framebuffer is 400 x 300 (landscape), 1 bit per pixel.
 * Physical panel is 300 x 400; landscape mapping is copied verbatim from
 * Waveshare official ESP-IDF example 11_U8G2_Test/components/port_bsp/display_bsp.cpp
 * (RLCD_SetLandscapePixel / InitLandscapeLUT).
 */
#define RLCD_WIDTH  400
#define RLCD_HEIGHT 300

#define RLCD_BLACK 0
#define RLCD_WHITE 1

esp_err_t rlcd_init(void);
void rlcd_clear(uint8_t color);
void rlcd_set_pixel(uint16_t x, uint16_t y, uint8_t color);
void rlcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t color);
void rlcd_draw_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t color);
void rlcd_draw_line(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint8_t color);
void rlcd_draw_circle(uint16_t cx, uint16_t cy, uint16_t r, uint8_t color);
void rlcd_draw_disc(uint16_t cx, uint16_t cy, uint16_t r, uint8_t color);
/* 5x7 ASCII font, scaled up for the big clock. */
void rlcd_draw_char(uint16_t x, uint16_t y, char c, uint8_t scale, uint8_t color);
void rlcd_draw_text(uint16_t x, uint16_t y, const char *text, uint8_t scale, uint8_t color);
/* Draws a row-major 1-bit image: bit 1 = ink, MSB first in each byte. */
void rlcd_draw_bitmap_1bpp(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *data, uint8_t color);

/* Bitmap CJK sizes with a baseline-aligned Latin/symbol overlay.
 * Each size has proportional letters, tabular digits and full-cell CJK. */
typedef enum {
    RLCD_FONT_SM = 0,   /* 12 px: author signature, fine print */
    RLCD_FONT_MD = 1,   /* 16 px: date, labels, percentages */
    RLCD_FONT_LG = 2,   /* 24 px: date block, quote body */
} rlcd_font_size_t;

void rlcd_draw_text_sz(uint16_t x, uint16_t y, const char *text,
                       rlcd_font_size_t sz, uint8_t color);
/* Width in pixels the text will occupy (left-aligned rendering). */
uint16_t rlcd_text_width_sz(const char *text, rlcd_font_size_t sz);
/*
 * Checks text that comes from the user (web console) before it is stored:
 * every character must exist in the bitmap font and there may be at most
 * `max_chars` characters. Returns NULL when the text is fine, otherwise a
 * pointer to the first offending character. `count` receives the number of
 * characters when it is not NULL.
 */
const char *rlcd_text_check(const char *text, size_t max_chars, size_t *count);
/*
 * Writes every non-ASCII character of the font as UTF-8 into `buf` (no NUL)
 * and returns the length in bytes. Call with buf == NULL to get that length.
 */
size_t rlcd_font_chars(char *buf, size_t cap);
void rlcd_flush(void);
/* Exclusive drawing owner only: route primitives to a separate 15000-byte
 * buffer, suppressing hardware flush. Pair every successful begin with end. */
bool rlcd_preview_begin(uint8_t *out,size_t n);
void rlcd_preview_end(void);
/* Only the display owner may call this after drawing. Raw panel packing. */
bool rlcd_copy_panel_frame(uint8_t *out,size_t n);

#ifdef __cplusplus
}
#endif
