#pragma once
#include <stddef.h>
#include "esp_err.h"
typedef struct{size_t rx_buffer_size,tx_buffer_size;} usb_serial_jtag_driver_config_t;
esp_err_t usb_serial_jtag_driver_install(const usb_serial_jtag_driver_config_t *);
esp_err_t usb_serial_jtag_driver_uninstall(void);
int usb_serial_jtag_read_bytes(void *,size_t,int);
int usb_serial_jtag_write_bytes(const void *,size_t,int);
