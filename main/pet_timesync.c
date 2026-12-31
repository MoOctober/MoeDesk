/*
 * Date/time verification over the network (SNTP -> PCF85063).
 *
 * Why this exists: the PCF85063 is a battery-backed counter, not a source of
 * truth - it drifts (a few seconds a day at room temperature) and after a
 * first power-up it starts from whatever stale value sits in its registers.
 * As soon as WiFi is up we ask an NTP server for the real time, convert it to
 * local time and write it back, so "2026年12月10日" on screen is the date the
 * rest of the world agrees on instead of "what the coin cell remembers".
 *
 * API facts (verified against esp-idf v5.5.6):
 *   components/esp_netif/include/esp_netif_sntp.h
 *     esp_netif_sntp_init(), esp_netif_sntp_sync_wait()
 *     ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(n, ESP_SNTP_SERVER_LIST(...))
 *   Re-sync period: CONFIG_LWIP_SNTP_UPDATE_DELAY (1 h)
 *   Servers need CONFIG_LWIP_SNTP_MAX_SERVERS >= 3 (set in sdkconfig).
 */

#include "pet_timesync.h"

#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"

#include "pet_config.h"
#include "pet_rtc.h"
#include "pet_net.h"

static const char *TAG = "pet_timesync";

/* Set from the SNTP callback (runs in the lwIP SNTP task). */
static volatile bool s_sync_pending = false;

static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    s_sync_pending = true;
}

/* Seconds-into-day difference between the RTC and the freshly synced clock.
 * Only meaningful on the same calendar day, which is the normal case. */
static int rtc_drift_seconds(const pet_time_t *rtc, const struct tm *loc)
{
    if (rtc->hour != loc->tm_hour || rtc->min != loc->tm_min) {
        return 0;
    }
    return (int)rtc->sec - loc->tm_sec;
}

static void write_back_to_rtc(void)
{
    time_t now = time(NULL);
    struct tm loc;
    localtime_r(&now, &loc);
    if (loc.tm_year < 100) {
        ESP_LOGW(TAG, "clock not set yet, skip RTC write");
        return;
    }

    pet_time_t rtc;
    int drift = 0;
    if (pet_rtc_read(&rtc) == ESP_OK) {
        drift = rtc_drift_seconds(&rtc, &loc);
    }

    esp_err_t err = pet_rtc_set((uint8_t)(loc.tm_year % 100),
                                (uint8_t)(loc.tm_mon + 1),
                                (uint8_t)loc.tm_mday,
                                (uint8_t)loc.tm_hour,
                                (uint8_t)loc.tm_min,
                                (uint8_t)loc.tm_sec);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "NTP %04d-%02d-%02d %02d:%02d:%02d -> RTC (was %+d s)",
                 loc.tm_year + 1900, loc.tm_mon + 1, loc.tm_mday,
                 loc.tm_hour, loc.tm_min, loc.tm_sec, drift);
    } else {
        ESP_LOGW(TAG, "RTC write failed: %s", esp_err_to_name(err));
    }
}

static void timesync_task(void *arg)
{
    (void)arg;

    /* Wi-Fi is brought up by pet_net; poll until the device has a network. */
    while (!pet_net_connected()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        3, ESP_SNTP_SERVER_LIST(PET_NTP_SERVER_1, PET_NTP_SERVER_2,
                                PET_NTP_SERVER_3));
    cfg.sync_cb = sntp_sync_cb;
    cfg.wait_for_sync = true;

    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP init failed: %s - RTC keeps running alone",
                 esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "SNTP started: %s / %s / %s", PET_NTP_SERVER_1,
             PET_NTP_SERVER_2, PET_NTP_SERVER_3);

    while (1) {
        if (s_sync_pending) {
            s_sync_pending = false;
            write_back_to_rtc();
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

esp_err_t pet_timesync_start(void)
{
    /* Local time = UTC+8. Needed because SNTP delivers UTC and the RTC stores
     * wall-clock calendar fields. */
    setenv("TZ", PET_TZ_POSIX, 1);
    tzset();

    BaseType_t ok = xTaskCreate(timesync_task, "timesync", 4096, NULL, 2, NULL);
    return (ok == pdPASS) ? ESP_OK : ESP_ERR_NO_MEM;
}
