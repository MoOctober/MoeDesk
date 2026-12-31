#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "content_config.h"      /* PET_QUOTE_COUNT */

#ifdef __cplusplus
extern "C" {
#endif

/*
 * User settings kept in the NVS flash partition (survive power loss).
 *
 * Everything that the device web console can change lives here. The screen
 * never reads this struct directly: call pet_settings_get() for a copy.
 *
 * The AI API key is stored but never handed out again. The web console only
 * learns whether a key is present (see pet_settings_t.ai_api_key_set).
 */

/* Character name: drawn at 24 px in a 232 px column -> 8 characters fit. */
#define PET_SET_NAME_MAX_CHARS      8
/* Quote format "line|line|author": body lines at 16 px, author at 12 px. */
#define PET_SET_QUOTE_FIELDS_MAX    3
#define PET_SET_QUOTE_BODY_CHARS    9
#define PET_SET_QUOTE_AUTHOR_CHARS  15     /* 45 bytes, fits the 48 byte field */
#define PET_SET_QUOTE_BYTES         112    /* stored string, including NUL:/n                                          9 + 9 + 15 CJK characters + 2 separators */
#define PET_SET_SSID_BYTES          33     /* 32 + NUL, Wi-Fi limit          */
#define PET_SET_PASS_BYTES          65     /* 64 + NUL, Wi-Fi limit          */
#define PET_SET_PASSWORD_BYTES      33     /* console password, 32 + NUL     */
#define PET_SET_URL_BYTES           129
#define PET_SET_MODEL_BYTES         49
#define PET_SET_KEY_BYTES           257

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;

    char wifi_ssid[PET_SET_SSID_BYTES];      /* empty = no network configured */
    char wifi_pass[PET_SET_PASS_BYTES];
    char admin_password[PET_SET_PASSWORD_BYTES];   /* empty = not set yet     */

    char character_name[PET_SET_NAME_MAX_CHARS * 4 + 1];
    char quotes[PET_QUOTE_COUNT][PET_SET_QUOTE_BYTES];
    uint8_t show_weather;                    /* 0 or 1                        */

    char ai_base_url[PET_SET_URL_BYTES];
    char ai_model[PET_SET_MODEL_BYTES];
    char ai_api_key[PET_SET_KEY_BYTES];
} pet_settings_t;

#define PET_SETTINGS_MAGIC   0x31454F53U   /* "MOES" */
#define PET_SETTINGS_VERSION 1U

/* Loads the saved settings, or fills in the defaults from content_config.h
 * and pet_config.h. nvs_flash_init() must have been called first. */
esp_err_t pet_settings_init(void);

/* Copy of the current settings. */
void pet_settings_get(pet_settings_t *out);

/* Saves the settings exactly as they are now. */
esp_err_t pet_settings_commit(void);

/* ---- validation (no side effects) ----
 * Every check returns ESP_OK or ESP_ERR_INVALID_ARG. On failure `err` gets a
 * short Chinese message for the web console. */

/* Text may contain characters the screen font does not have. */
esp_err_t pet_settings_check_name(const char *name, char *err, size_t err_len);
esp_err_t pet_settings_check_quote(int index, const char *quote, char *err,
                                   size_t err_len);
esp_err_t pet_settings_check_wifi(const char *ssid, const char *pass,
                                  char *err, size_t err_len);
esp_err_t pet_settings_check_password(const char *password, char *err,
                                      size_t err_len);
esp_err_t pet_settings_check_ai(const char *base_url, const char *model,
                                const char *api_key, char *err, size_t err_len);

/* ---- apply (values must have been checked first) ----
 * Each call changes the in-memory settings and saves them. */
esp_err_t pet_settings_set_name(const char *name);
esp_err_t pet_settings_set_quote(int index, const char *quote);
bool pet_random_quotes(void);
/* Bit 0: automatic portrait rotation; legacy bits are ignored. */
void pet_tiles_get(uint32_t out[3]);
esp_err_t pet_tiles_set(const uint32_t values[3]);
uint32_t pet_extra_display(void);
esp_err_t pet_set_extra_display(uint32_t config);
esp_err_t pet_set_random_quotes(bool on);
uint8_t pet_settings_layout(void);
esp_err_t pet_settings_set_layout(uint8_t id);
esp_err_t pet_settings_apply_layout(uint8_t id);
esp_err_t pet_settings_set_show_weather(bool on);
/* Saves the network for the next boot. pet_net applies it live. */
esp_err_t pet_settings_set_wifi(const char *ssid, const char *pass);
/* Any pointer may be NULL to leave that field unchanged. */
esp_err_t pet_settings_set_ai(const char *base_url, const char *model,
                              const char *api_key);
esp_err_t pet_settings_set_password(const char *password);

bool pet_settings_password_is_set(void);
/* True when `attempt` matches the console password. */
bool pet_settings_password_ok(const char *attempt);

#ifdef __cplusplus
}
#endif
