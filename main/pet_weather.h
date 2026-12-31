#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t pet_weather_init(void);
esp_err_t pet_weather_update(void);
/* temp_c in °C, humidity_pct in %RH, wmo_code = WMO weather code. */
bool pet_weather_get(int *temp_c, int *humidity_pct, int *wmo_code);
/* True after the STA interface has obtained an IP address. */

#ifdef __cplusplus
}
#endif
