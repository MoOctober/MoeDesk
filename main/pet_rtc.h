#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t year;   /* 0..99 (PCF85063 2-digit year) */
    uint8_t mon;    /* 1..12 */
    uint8_t day;    /* 1..31 */
    uint8_t hour;   /* 0..23, 24-hour mode */
    uint8_t min;
    uint8_t sec;
    uint8_t wday;   /* 0=Sunday .. 6=Saturday, per PCF85063 datasheet Table 25 */
} pet_time_t;

esp_err_t pet_rtc_init(void);
esp_err_t pet_rtc_read(pet_time_t *out);
esp_err_t pet_rtc_set(uint8_t year, uint8_t mon, uint8_t day,
                      uint8_t hour, uint8_t min, uint8_t sec);

#ifdef __cplusplus
}
#endif
