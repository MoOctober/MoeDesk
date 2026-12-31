#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "pet_storage_path.h"
/* Persistent schema separate from legacy NVS settings. Logical row-major
 * 1-bit pixels, MSB first, one = black; no BMP header. */
#define MEDIA_PAGES 9 /* persisted capacity */
#define MEDIA_ACTIVE_PAGES 8
#define MEDIA_PHOTO_BYTES 15000
#define MEDIA_PATH_BYTES (PET_SD_PATH_MAX+1)
#define MEDIA_MAGIC 0x374D444DU
typedef struct {
    uint8_t count, order[MEDIA_PAGES], boot;
    uint16_t seconds; /* 0 manual, otherwise 10..600 */
} media_nav_t;
typedef struct {
    uint32_t magic;
    media_nav_t nav;
    char portrait[3][MEDIA_PATH_BYTES];
    char wallpaper[MEDIA_PATH_BYTES];
} media_config_t;
void media_defaults(media_config_t *c);
bool media_valid(const media_config_t *c);
bool media_has(const media_nav_t *n,unsigned page);
unsigned media_next(const media_nav_t *n,unsigned page);
bool media_interval(unsigned seconds);
size_t media_art_bytes(unsigned slot);
bool media_read(const char *path,uint8_t *out,size_t n);
bool media_bind_theme(media_config_t *cfg,const char *art[3],const char *wall);
bool media_file_valid(const char *path,size_t n);
esp_err_t media_init(void);
void media_get(media_config_t *c);
void media_nav_get(media_nav_t *nav);
uint32_t media_revision(void);
void media_touch(void);
esp_err_t media_save(const media_config_t *c);
