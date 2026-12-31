#include "pet_lyrics.h"
#include "pet_art.h"
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "rlcd.h"
#include "pet_config.h"
#include "pet_rtc.h"
#include "pet_weather.h"
#include "pet_timesync.h"
#include "pet_sdcard.h"
#include "pet_media.h"
#include "pet_battery.h"
#include "pet_button.h"
#include "pet_app.h"
#include "pet_net.h"
#include "pet_http.h"
#include "pet_usb.h"
#include "pet_history.h"
#include "pet_health.h"
#include "esp_ota_ops.h"
#include "pet_settings.h"
#include "pet_daily.h"

static const char *TAG = "moedesk";

static void key_short(void *arg)
{
    (void)arg;
    pet_app_next_page();
}

static void key_long(void *arg)
{
    (void)arg;
    pet_app_home();
}

/* Weather is refreshed from Open-Meteo while the device has a network; with
 * no network it simply retries later and the screen keeps the last values. */
static void weather_task(void *arg)
{
    (void)arg;
    unsigned remaining=0;
    while (1) {
        pet_settings_t settings;
        pet_settings_get(&settings);
        if (!settings.show_weather) { remaining=0; vTaskDelay(pdMS_TO_TICKS(10000)); continue; }
        if(remaining){remaining--;vTaskDelay(pdMS_TO_TICKS(10000));continue;}
        uint32_t wait_ms = (pet_weather_update() == ESP_OK)
                               ? PET_WEATHER_INTERVAL_MS : (60 * 1000);
        remaining=wait_ms/10000;
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "MoeDesk %s starting", MOEDESK_VERSION);

    ESP_ERROR_CHECK(rlcd_init());
    ESP_ERROR_CHECK(pet_rtc_init());
    ESP_ERROR_CHECK(pet_battery_init());

#if PET_RTC_SET_AT_BOOT
    ESP_ERROR_CHECK(pet_rtc_set(PET_RTC_INIT_YEAR, PET_RTC_INIT_MONTH, PET_RTC_INIT_DAY,
                                PET_RTC_INIT_HOUR, PET_RTC_INIT_MIN, PET_RTC_INIT_SEC));
    ESP_LOGW(TAG, "RTC was set from pet_config.h - remember to set PET_RTC_SET_AT_BOOT to 0");
#endif

    /* Settings both live in NVS. */
    esp_err_t err = nvs_flash_init();
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(pet_settings_init());

    pet_ui_init();

    /* Probe the onboard Micro SD slot (read-only listing; never formats). */
    art_init();
    pet_lyrics_init();
    pet_sdcard_init();
    pet_health_init();
    ESP_ERROR_CHECK(media_init());
    ESP_ERROR_CHECK(office_init());
    esp_err_t history_err=history_start();if(history_err!=ESP_OK)ESP_LOGW(TAG,"History unavailable: %s",esp_err_to_name(history_err));

    /* Start the display owner before enabling KEY. */
    ESP_ERROR_CHECK(pet_net_init());
    ESP_ERROR_CHECK(pet_daily_start());
    ESP_ERROR_CHECK(pet_app_start());
    ESP_ERROR_CHECK(pet_button_init(key_short, key_long, NULL));

    /* Network first, then the console on top of it. The console also runs
     * while the device is still connecting, on the setup hotspot. */
    ESP_ERROR_CHECK(pet_http_start());
    esp_err_t usb_err=pet_usb_start();if(usb_err!=ESP_OK)ESP_LOGW(TAG,"USB transport unavailable: %s",esp_err_to_name(usb_err));

    if(xTaskCreate(weather_task, "weather", 10240, NULL, 2, NULL)!=pdPASS)
        ESP_LOGW(TAG,"Weather task unavailable");
    /* Date/time verification: SNTP -> RTC, keeps the calendar date right. */
    ESP_ERROR_CHECK(pet_timesync_start());
    const esp_partition_t *running=esp_ota_get_running_partition();esp_ota_img_states_t state;
    if(running&&esp_ota_get_state_partition(running,&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY){
        /* Keep IDF's pending status if no real display frame was captured.
         * No forced reboot, and an absent SD card or Wi-Fi is not a failure. */
        for(unsigned i=0;i<600 && !pet_app_frame_ready();i++){
            if(i==100)ESP_LOGW(TAG,"Waiting for initial display frame before OTA validation");
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if(!pet_app_frame_ready()) ESP_LOGW(TAG,"OTA pending: first frame unavailable");
        else if(esp_ota_mark_app_valid_cancel_rollback()!=ESP_OK) ESP_LOGW(TAG,"OTA validation failed");
    }
}
