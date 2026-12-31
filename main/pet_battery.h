#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool valid;
    int voltage_mv;      /* 18650 pack voltage after the 1:3 divider */
    uint8_t percent;     /* 0..100, official Waveshare linear mapping */
} pet_battery_t;

esp_err_t pet_battery_init(void);
pet_battery_t pet_battery_read(void);

#ifdef __cplusplus
}
#endif
