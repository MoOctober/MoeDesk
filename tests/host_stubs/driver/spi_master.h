/* PC stand-in for driver/spi_master.h, used only by tests/web_parity.c. */
#pragma once
#define SPI3_HOST 3
#define SPI_DMA_CH_AUTO 0
typedef struct {
    int mosi_io_num, miso_io_num, sclk_io_num, quadwp_io_num, quadhd_io_num;
    int max_transfer_sz;
} spi_bus_config_t;
static inline int spi_bus_initialize(int host, const spi_bus_config_t *cfg, int dma)
{ (void)host; (void)cfg; (void)dma; return 0; }
