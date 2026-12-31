#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start the SNTP client task. It waits for the WiFi link, syncs once, writes
 * the result into the PCF85063, then follows the lwIP periodic re-sync
 * (CONFIG_LWIP_SNTP_UPDATE_DELAY, 1 h) and refreshes the RTC every time.
 * No-op when PET_WIFI_SSID is empty. */
esp_err_t pet_timesync_start(void);

#ifdef __cplusplus
}
#endif
