#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*pet_key_cb_t)(void *arg);

esp_err_t pet_button_init(pet_key_cb_t short_cb, pet_key_cb_t long_cb, void *arg);

#ifdef __cplusplus
}
#endif
