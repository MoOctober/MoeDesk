#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Common non-secret snapshot for authenticated USB status and HTTP.
 * Memory counters refer to internal byte-addressable RAM, not PSRAM.
 * sd: 0 not mounted at startup, 1 root readable, 2 last root probe failed. */
typedef struct {
    uint32_t boot, up, free, low, largest, sd, io, miss, wr;
} pet_health_t;
void pet_health_init(void);
void pet_health_probe(void);
void pet_health_read(pet_health_t *out);
void pet_health_resource_miss(void);
void pet_health_write_failure(void);
