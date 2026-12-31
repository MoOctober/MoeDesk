/* PC stand-in for esp_heap_caps.h, used only by tests/web_parity.c. */
#pragma once
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_INTERNAL 4
size_t heap_caps_get_free_size(unsigned caps);
size_t heap_caps_get_minimum_free_size(unsigned caps);
size_t heap_caps_get_largest_free_block(unsigned caps);
static inline void *heap_caps_malloc(size_t n, int caps) { (void)caps; return malloc(n); }
