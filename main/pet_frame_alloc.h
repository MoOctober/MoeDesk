#pragma once
#include <stdlib.h>
#include "esp_heap_caps.h"

/* Temporary CPU-only previews, never SPI DMA buffers. Preserve internal RAM
 * for transport stacks whenever the board has PSRAM available. */
static inline void *pet_frame_alloc(size_t size) {
    if (!size) return NULL;
    void *p=heap_caps_malloc(size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(size);
}
