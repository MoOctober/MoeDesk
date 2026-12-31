/* PC stand-in for esp_lcd_panel_io.h, used only by tests/web_parity.c. */
#pragma once
typedef struct esp_lcd_panel_io_t *esp_lcd_panel_io_handle_t;
static inline int esp_lcd_panel_io_tx_param(esp_lcd_panel_io_handle_t io, int cmd,
                                            const void *data, int len)
{ (void)io; (void)cmd; (void)data; (void)len; return 0; }
static inline int esp_lcd_panel_io_tx_color(esp_lcd_panel_io_handle_t io, int lcd_cmd,
                                            const void *data, int len)
{ (void)io; (void)lcd_cmd; (void)data; (void)len; return 0; }
