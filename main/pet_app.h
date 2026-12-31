#pragma once
#include <stddef.h>
#include "pet_ui.h"
typedef enum { PET_PAGE_HOME, PET_PAGE_CLOCK, PET_PAGE_LYRICS, PET_PAGE_DAILY, PET_PAGE_WALLPAPER, PET_PAGE_WORK, PET_PAGE_NETWORK, PET_PAGE_PC, PET_PAGE_COUNT } pet_page_t;
esp_err_t pet_app_start(void);
void pet_app_next_page(void);
void pet_app_home(void);
bool pet_app_select(pet_page_t page);
#ifdef ESP_PLATFORM
void pet_app_media_changed(void);
#endif
pet_page_t pet_app_page(void);
void pet_app_device_state(pet_state_t *out);

#ifdef ESP_PLATFORM
bool pet_app_frame_ready(void);
bool pet_app_screen_frame(uint8_t *out,size_t n);
/* Draw a candidate to a separate buffer; does not change the selected page. */
bool pet_app_preview_frame(pet_page_t page,uint8_t *out,size_t n);
bool pet_app_preview_layout(unsigned layout,uint8_t *out,size_t n);
bool pet_app_preview_resource(unsigned slot,const char *path,uint8_t *out,size_t n);
#endif
