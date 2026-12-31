/* PC stand-in for esp_lcd_io_spi.h, used only by tests/web_parity.c. */
#pragma once
#include "esp_lcd_panel_io.h"
typedef int esp_lcd_spi_bus_handle_t;
typedef struct {
    int dc_gpio_num, cs_gpio_num, pclk_hz, lcd_cmd_bits, lcd_param_bits, spi_mode;
    int trans_queue_depth;
} esp_lcd_panel_io_spi_config_t;
static inline int esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t bus,
                                           const esp_lcd_panel_io_spi_config_t *cfg,
                                           esp_lcd_panel_io_handle_t *io)
{ (void)bus; (void)cfg; (void)io; return 0; }
