/*
 * Minimal 1-bit ST7305 / RLCD 4.2 driver for ESP-IDF.
 *
 * ALL hardware parameters below come from Waveshare official material:
 *  - docs.waveshare.net/ESP32-S3-RLCD-4.2/Resources-And-Documents/
 *  - docs.waveshare.net/ESP32-S3-RLCD-4.2/ESP-IDF/
 *  - official repo examples/esp-idf/11_U8G2_Test/main/user_config.h
 *      DC=GPIO5 CS=GPIO40 SCK=GPIO11 MOSI=GPIO12 RST=GPIO41 TE=GPIO6
 *  - official repo examples/esp-idf/11_U8G2_Test/components/port_bsp/display_bsp.cpp
 *      SPI3_HOST, pclk 20 MHz, spi mode 0, 8-bit cmd/param, full init sequence,
 *      landscape pixel packing and full-frame 0x2A/0x2B/0x2C refresh.
 *  - official repo examples/esp-idf/11_U8G2_Test/components/u8g2_st7305/u8g2_st7305.c
 *      physical pixel_width=300, pixel_height=400, rotation U8G2_R1 -> 400x300.
 *
 * Nothing in this file is guessed. If a hardware value is not documented in
 * those sources, it is simply not used here.
 */

#include <stdbool.h>
#include "rlcd.h"

#include <string.h>
#include "cjk_font.h"
#include "aligned_font.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_io_spi.h"

/* ---------- Pinout / bus (official user_config.h + display_bsp.cpp) ---------- */
#define PIN_DC   GPIO_NUM_5
#define PIN_CS   GPIO_NUM_40
#define PIN_SCK  GPIO_NUM_11
#define PIN_MOSI GPIO_NUM_12
#define PIN_RST  GPIO_NUM_41
#define LCD_SPI_HOST SPI3_HOST
#define LCD_PCLK_HZ  (20 * 1000 * 1000)

/* ---------- 5x7 ASCII font (software asset, not hardware) ---------- */
static const uint8_t s_font[128][5] = {
    [' '] = {0x00, 0x00, 0x00, 0x00, 0x00},
    ['0'] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
    ['1'] = {0x00, 0x42, 0x7F, 0x40, 0x00},
    ['2'] = {0x42, 0x61, 0x51, 0x49, 0x46},
    ['3'] = {0x21, 0x41, 0x45, 0x4B, 0x31},
    ['4'] = {0x18, 0x14, 0x12, 0x7F, 0x10},
    ['5'] = {0x27, 0x45, 0x45, 0x45, 0x39},
    ['6'] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
    ['7'] = {0x01, 0x71, 0x09, 0x05, 0x03},
    ['8'] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9'] = {0x06, 0x49, 0x49, 0x29, 0x1E},
    ['A'] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
    ['B'] = {0x7F, 0x49, 0x49, 0x49, 0x36},
    ['C'] = {0x3E, 0x41, 0x41, 0x41, 0x22},
    ['D'] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
    ['E'] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['F'] = {0x7F, 0x09, 0x09, 0x09, 0x01},
    ['G'] = {0x3E, 0x41, 0x49, 0x49, 0x7A},
    ['H'] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I'] = {0x00, 0x41, 0x7F, 0x41, 0x00},
    ['J'] = {0x20, 0x40, 0x41, 0x3F, 0x01},
    ['K'] = {0x7F, 0x08, 0x14, 0x22, 0x41},
    ['L'] = {0x7F, 0x40, 0x40, 0x40, 0x40},
    ['M'] = {0x7F, 0x02, 0x0C, 0x02, 0x7F},
    ['N'] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['O'] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['P'] = {0x7F, 0x09, 0x09, 0x09, 0x06},
    ['Q'] = {0x3E, 0x41, 0x51, 0x21, 0x5E},
    ['R'] = {0x7F, 0x09, 0x19, 0x29, 0x46},
    ['S'] = {0x46, 0x49, 0x49, 0x49, 0x31},
    ['T'] = {0x01, 0x01, 0x7F, 0x01, 0x01},
    ['U'] = {0x3F, 0x40, 0x40, 0x40, 0x3F},
    ['V'] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
    ['W'] = {0x3F, 0x40, 0x38, 0x40, 0x3F},
    ['X'] = {0x63, 0x14, 0x08, 0x14, 0x63},
    ['Y'] = {0x07, 0x08, 0x70, 0x08, 0x07},
    ['Z'] = {0x61, 0x51, 0x49, 0x45, 0x43},
    [':'] = {0x00, 0x36, 0x36, 0x00, 0x00},
    ['-'] = {0x08, 0x08, 0x08, 0x08, 0x08},
    ['.'] = {0x00, 0x60, 0x60, 0x00, 0x00},
    ['?'] = {0x02, 0x01, 0x51, 0x09, 0x06},
    ['+'] = {0x08, 0x08, 0x3E, 0x08, 0x08},
    ['/'] = {0x20, 0x10, 0x08, 0x04, 0x02},
};

static esp_lcd_panel_io_handle_t s_io = NULL;
static uint8_t *s_fb = NULL;
static size_t s_fb_len = 0;
static bool s_initialized = false;
/* Separate memory from the physical DMA framebuffer. The application
 * serializes normal and offscreen drawing with its render mutex. */
static uint8_t *s_preview_fb = NULL;
static uint8_t *draw_buffer(void){return s_preview_fb?s_preview_fb:s_fb;}
bool rlcd_preview_begin(uint8_t *out,size_t n){
    if(!out||!s_fb||out==s_fb||n!=s_fb_len||s_preview_fb)return false;
    s_preview_fb=out;return true;
}
void rlcd_preview_end(void){s_preview_fb=NULL;}

/* ---------- low level (official display_bsp.cpp) ---------- */
static void lcd_cmd(uint8_t reg)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, reg, NULL, 0));
}

static void lcd_dat(uint8_t data)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, -1, &data, 1));
}

static void lcd_dat_buf(const uint8_t *data, size_t len)
{
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(s_io, -1, data, len));
}

static void lcd_hardware_reset(void)
{
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

static void lcd_init_sequence(void)
{
    lcd_hardware_reset();

    lcd_cmd(0xD6); lcd_dat(0x17); lcd_dat(0x02);           /* NVM Load Control */
    lcd_cmd(0xD1); lcd_dat(0x01);                          /* Booster Enable */
    lcd_cmd(0xC0); lcd_dat(0x11); lcd_dat(0x04);           /* Gate Voltage Control */
    lcd_cmd(0xC1); lcd_dat(0x69); lcd_dat(0x69); lcd_dat(0x69); lcd_dat(0x69); /* VSHP */
    lcd_cmd(0xC2); lcd_dat(0x19); lcd_dat(0x19); lcd_dat(0x19); lcd_dat(0x19);
    lcd_cmd(0xC4); lcd_dat(0x4B); lcd_dat(0x4B); lcd_dat(0x4B); lcd_dat(0x4B);
    lcd_cmd(0xC5); lcd_dat(0x19); lcd_dat(0x19); lcd_dat(0x19); lcd_dat(0x19);
    lcd_cmd(0xD8); lcd_dat(0x80); lcd_dat(0xE9);
    lcd_cmd(0xB2); lcd_dat(0x02);
    lcd_cmd(0xB3);
    {
        const uint8_t v[] = {0xE5, 0xF6, 0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45};
        lcd_dat_buf(v, sizeof(v));
    }
    lcd_cmd(0xB4);
    {
        const uint8_t v[] = {0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45};
        lcd_dat_buf(v, sizeof(v));
    }
    lcd_cmd(0x62); lcd_dat(0x32); lcd_dat(0x03); lcd_dat(0x1F);
    lcd_cmd(0xB7); lcd_dat(0x13);
    lcd_cmd(0xB0); lcd_dat(0x64);
    lcd_cmd(0x11);                                         /* Sleep Out */
    vTaskDelay(pdMS_TO_TICKS(200));
    lcd_cmd(0xC9); lcd_dat(0x00);
    lcd_cmd(0x36); lcd_dat(0x48);                          /* MADCTL: official value */
    lcd_cmd(0x3A); lcd_dat(0x11);
    lcd_cmd(0xB9); lcd_dat(0x20);
    lcd_cmd(0xB8); lcd_dat(0x29);
    lcd_cmd(0x21);                                         /* Display Inversion On */
    lcd_cmd(0x2A); lcd_dat(0x12); lcd_dat(0x2A);           /* Column address */
    lcd_cmd(0x2B); lcd_dat(0x00); lcd_dat(0xC7);           /* Page address */
    lcd_cmd(0x35); lcd_dat(0x00);
    lcd_cmd(0xD0); lcd_dat(0xFF);
    lcd_cmd(0x38);                                         /* HPM */
    lcd_cmd(0x29);                                         /* Display On */
}

esp_err_t rlcd_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    gpio_config_t rst_conf = {
        .pin_bit_mask = (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&rst_conf));
    gpio_set_level(PIN_RST, 1);

    spi_bus_config_t buscfg = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = RLCD_WIDTH * RLCD_HEIGHT,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = PIN_DC,
        .cs_gpio_num = PIN_CS,
        .pclk_hz = LCD_PCLK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(
        (esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_config, &s_io));

    s_fb_len = (size_t)(RLCD_WIDTH * RLCD_HEIGHT / 8);
    s_fb = (uint8_t *)heap_caps_malloc(s_fb_len, MALLOC_CAP_SPIRAM);
    if (s_fb == NULL) {
        return ESP_ERR_NO_MEM;
    }

    lcd_init_sequence();
    rlcd_clear(RLCD_WHITE);
    rlcd_flush();
    s_initialized = true;
    return ESP_OK;
}

/* ---------- framebuffer drawing ---------- */
void rlcd_clear(uint8_t color)
{
    uint8_t *fb=draw_buffer();
    if (!fb) return;
    memset(fb, color ? 0xFF : 0x00, s_fb_len);
}

void rlcd_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    uint8_t *fb=draw_buffer();
    if (!fb || x >= RLCD_WIDTH || y >= RLCD_HEIGHT) {
        return;
    }
    /* Exactly the official landscape LUT:
     * inv_y = H-1-y; index = (x/2)*(H/4) + (inv_y/4);
     * bit   = 7 - ((inv_y%4)*2 + (x%2));
     */
    const uint16_t inv_y = (uint16_t)(RLCD_HEIGHT - 1 - y);
    const uint32_t index = (uint32_t)(x / 2) * (RLCD_HEIGHT / 4) + (inv_y / 4);
    const uint8_t bit = (uint8_t)(7 - ((inv_y % 4) * 2 + (x % 2)));
    if (color) {
        fb[index] |= (uint8_t)(1U << bit);
    } else {
        fb[index] &= (uint8_t)~(1U << bit);
    }
}

void rlcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t color)
{
    for (uint16_t yy = y; yy < y + h; yy++) {
        for (uint16_t xx = x; xx < x + w; xx++) {
            rlcd_set_pixel(xx, yy, color);
        }
    }
}

void rlcd_draw_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t color)
{
    rlcd_fill_rect(x, y, w, 1, color);
    rlcd_fill_rect(x, (uint16_t)(y + h - 1), w, 1, color);
    rlcd_fill_rect(x, y, 1, h, color);
    rlcd_fill_rect((uint16_t)(x + w - 1), y, 1, h, color);
}

void rlcd_draw_line(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint8_t color)
{
    /* Standard Bresenham with absolute step distances. Using signed deltas
     * here would loop forever for lines drawn leftwards or upwards. */
    int16_t x = (int16_t)x0;
    int16_t y = (int16_t)y0;
    int16_t xd = (int16_t)x1 - x;
    int16_t yd = (int16_t)y1 - y;
    int16_t dx = xd >= 0 ? xd : (int16_t)-xd;
    int16_t dy = -(yd >= 0 ? yd : (int16_t)-yd);
    int16_t sx = x < (int16_t)x1 ? 1 : -1;
    int16_t sy = y < (int16_t)y1 ? 1 : -1;
    int16_t err = dx + dy;
    while (1) {
        rlcd_set_pixel((uint16_t)x, (uint16_t)y, color);
        if (x == (int16_t)x1 && y == (int16_t)y1) {
            break;
        }
        int16_t e2 = (int16_t)(2 * err);
        if (e2 >= dy) {
            err += dy;
            x = (int16_t)(x + sx);
        }
        if (e2 <= dx) {
            err += dx;
            y = (int16_t)(y + sy);
        }
    }
}

void rlcd_draw_circle(uint16_t cx, uint16_t cy, uint16_t r, uint8_t color)
{
    int16_t x = (int16_t)r;
    int16_t y = 0;
    int16_t err = 1 - (int16_t)r;
    while (x >= y) {
        rlcd_set_pixel((uint16_t)(cx + x), (uint16_t)(cy + y), color);
        rlcd_set_pixel((uint16_t)(cx + y), (uint16_t)(cy + x), color);
        rlcd_set_pixel((uint16_t)(cx - y), (uint16_t)(cy + x), color);
        rlcd_set_pixel((uint16_t)(cx - x), (uint16_t)(cy + y), color);
        rlcd_set_pixel((uint16_t)(cx - x), (uint16_t)(cy - y), color);
        rlcd_set_pixel((uint16_t)(cx - y), (uint16_t)(cy - x), color);
        rlcd_set_pixel((uint16_t)(cx + y), (uint16_t)(cy - x), color);
        rlcd_set_pixel((uint16_t)(cx + x), (uint16_t)(cy - y), color);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

void rlcd_draw_disc(uint16_t cx, uint16_t cy, uint16_t r, uint8_t color)
{
    int32_t rr = (int32_t)r * r;
    for (int32_t yy = -(int32_t)r; yy <= (int32_t)r; yy++) {
        for (int32_t xx = -(int32_t)r; xx <= (int32_t)r; xx++) {
            if (xx * xx + yy * yy <= rr) {
                rlcd_set_pixel((uint16_t)((int32_t)cx + xx),
                               (uint16_t)((int32_t)cy + yy), color);
            }
        }
    }
}

void rlcd_draw_char(uint16_t x, uint16_t y, char c, uint8_t scale, uint8_t color)
{
    if ((uint8_t)c >= 128) {
        return;
    }
    const uint8_t *g = s_font[(uint8_t)c];
    if (scale == 0) {
        scale = 1;
    }
    for (uint8_t col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (uint8_t row = 0; row < 7; row++) {
            if (bits & (1U << row)) {
                rlcd_fill_rect((uint16_t)(x + col * scale),
                               (uint16_t)(y + row * scale),
                               scale, scale, color);
            }
        }
    }
}

void rlcd_draw_text(uint16_t x, uint16_t y, const char *text, uint8_t scale, uint8_t color)
{
    if (text == NULL) {
        return;
    }
    uint16_t cursor = x;
    const uint8_t step = (uint8_t)(6 * (scale == 0 ? 1 : scale));
    while (*text != '\0') {
        rlcd_draw_char(cursor, y, *text, scale, color);
        cursor = (uint16_t)(cursor + step);
        text++;
    }
}

void rlcd_draw_bitmap_1bpp(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const uint8_t *data, uint8_t color)
{
    if (data == NULL) {
        return;
    }
    const uint16_t row_bytes = (uint16_t)((w + 7) / 8);
    for (uint16_t yy = 0; yy < h; yy++) {
        for (uint16_t xx = 0; xx < w; xx++) {
            uint8_t bit = (uint8_t)((data[(uint32_t)yy * row_bytes + xx / 8] >>
                                     (7 - (xx % 8))) & 1U);
            if (bit) {
                rlcd_set_pixel((uint16_t)(x + xx), (uint16_t)(y + yy), color);
            }
        }
    }
}

static uint32_t utf8_next(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    unsigned char c = s[0];
    if (c < 0x80) {
        *p = (const char *)(s + 1);
        return c;
    }
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *p = (const char *)(s + 2);
        return ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *p = (const char *)(s + 3);
        return ((uint32_t)(c & 0x0F) << 12) |
               ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *p = (const char *)(s + 4);
        return ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
               ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
    }
    *p = (const char *)(s + 1);
    return (uint32_t)'?';
}

static const uint8_t *cjk_lookup(const cjk_font_t *f, uint32_t cp)
{
    /* All generated codepoint tables are sorted. */
    unsigned lo=0,hi=f->count;
    while(lo<hi){
        unsigned mid=lo+(hi-lo)/2;
        if(f->cps[mid]<cp)lo=mid+1;
        else if(f->cps[mid]>cp)hi=mid;
        else return f->blob+(uint32_t)mid*f->h*f->row_bytes;
    }
    return NULL;
}

/* Latin and punctuation share one baseline per size. The original CJK
 * glyphs retain their full-cell advances and coverage. The same lookup
 * serves layout measurement and drawing, including missing characters. */
typedef struct {
    const uint8_t *data;
    uint16_t advance;
} text_glyph_t;

static text_glyph_t text_glyph(const cjk_font_t *f, rlcd_font_size_t sz, uint32_t cp)
{
    unsigned lo = 0, hi = ALIGNED_COUNT;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (aligned_cps[mid] < cp) lo = mid + 1;
        else if (aligned_cps[mid] > cp) hi = mid;
        else {
            const aligned_font_t *a = &aligned_fonts[sz];
            return (text_glyph_t){a->blob + (uint32_t)mid * f->h * f->row_bytes,
                                  a->advance[mid]};
        }
    }
    return (text_glyph_t){cjk_lookup(f, cp), f->w};
}

static void cjk_draw_glyph(const cjk_font_t *f, text_glyph_t glyph,
                           uint16_t x, uint16_t y, uint8_t color)
{
    if (!glyph.data) {
        rlcd_draw_rect(x+2, y+2, f->w-4, f->h-4, color);
        return;
    }
    for (uint16_t yy = 0; yy < f->h; yy++) {
        const uint8_t *row = glyph.data + (uint32_t)yy * f->row_bytes;
        for (uint16_t xx = 0; xx < glyph.advance; xx++) {
            if (!(row[xx / 8] & (uint8_t)(0x80U >> (xx % 8)))) {
                rlcd_set_pixel((uint16_t)(x + xx), (uint16_t)(y + yy), color);
            }
        }
    }
}

void rlcd_draw_text_sz(uint16_t x, uint16_t y, const char *text,
                       rlcd_font_size_t sz, uint8_t color)
{
    if (text == NULL || (unsigned)sz > RLCD_FONT_LG) return;
    const cjk_font_t *f = &g_cjk_fonts[sz];
    uint32_t cursor = x;
    const char *p = text;
    while (*p != '\0' && cursor < RLCD_WIDTH) {
        text_glyph_t glyph = text_glyph(f, sz, utf8_next(&p));
        cjk_draw_glyph(f, glyph, (uint16_t)cursor, y, color);
        cursor += glyph.advance;
    }
}

uint16_t rlcd_text_width_sz(const char *text, rlcd_font_size_t sz)
{
    if (text == NULL || (unsigned)sz > RLCD_FONT_LG) return 0;
    const cjk_font_t *f = &g_cjk_fonts[sz];
    uint32_t w = 0;
    const char *p = text;
    while (*p != '\0') {
        w += text_glyph(f, sz, utf8_next(&p)).advance;
        if (w >= UINT16_MAX) return UINT16_MAX;
    }
    return (uint16_t)w;
}

const char *rlcd_text_check(const char *text, size_t max_chars, size_t *count)
{
    size_t n = 0;
    if (text == NULL) {
        return "";
    }
    const char *p = text;
    while (*p != '\0') {
        const char *here = p;
        uint32_t cp = utf8_next(&p);
        /* Space is drawn as a blank by rlcd_draw_text_sz and is always fine;
         * other ASCII control characters (newline, tab, ...) are not. */
        bool ok = (cp >= 0x20 && cp <= 0x7e && cp != '|') ||
                  (cp >= 0x80 && cjk_lookup(CJK_FONT_LG, cp) != NULL);
        if (!ok || n >= max_chars) {
            if (count != NULL) {
                *count = n;
            }
            return here;
        }
        n++;
    }
    if (count != NULL) {
        *count = n;
    }
    return NULL;
}

size_t rlcd_font_chars(char *buf, size_t cap)
{
    const cjk_font_t *f = CJK_FONT_LG;
    size_t used = 0;
    for (uint16_t i = 0; i < f->count; i++) {
        uint32_t cp = f->cps[i];
        if (cp < 0x80) {
            continue;
        }
        char utf8[4];
        size_t n;
        if (cp < 0x800) {
            utf8[0] = (char)(0xC0 | (cp >> 6));
            utf8[1] = (char)(0x80 | (cp & 0x3F));
            n = 2;
        } else {
            utf8[0] = (char)(0xE0 | (cp >> 12));
            utf8[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            utf8[2] = (char)(0x80 | (cp & 0x3F));
            n = 3;
        }
        if (buf != NULL && used + n <= cap) {
            memcpy(buf + used, utf8, n);
        }
        used += n;
    }
    return used;
}

void rlcd_flush(void)
{
    if (s_preview_fb || !s_initialized || s_fb == NULL) {
        return;
    }
    lcd_cmd(0x2A); lcd_dat(0x12); lcd_dat(0x2A);
    lcd_cmd(0x2B); lcd_dat(0x00); lcd_dat(0xC7);
    lcd_cmd(0x2C);
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(s_io, -1, s_fb, (int)s_fb_len));
}

bool rlcd_copy_panel_frame(uint8_t *out,size_t n){
    if(!out || !s_fb || n!=s_fb_len)return false;
    memcpy(out,s_fb,n);
    return true;
}
