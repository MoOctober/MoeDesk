#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
void art_init(void);
uint32_t art_revision(void);
esp_err_t art_store(unsigned id,const uint8_t *data,size_t n);
bool art_read(unsigned id,uint8_t *data);
