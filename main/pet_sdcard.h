#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Mount the onboard Micro SD card at /sdcard and log its type / capacity /
 * root directory. Safe to call once at boot; if no card is present it just
 * logs a warning and returns an error, leaving the rest of the app untouched. */
esp_err_t pet_sdcard_init(void);
bool pet_sdcard_available(void);
bool pet_sdcard_space(uint64_t *total, uint64_t *free_bytes);

#ifdef __cplusplus
}
#endif
