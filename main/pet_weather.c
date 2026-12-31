#include "pet_fresh.h"
#include "esp_timer.h"
/*
 * Weather from Open-Meteo (no API key). Software only - no hardware parameters.
 *
 * API facts (verified 2026-12-09):
 *   https://open-meteo.com/en/docs
 *   GET https://api.open-meteo.com/v1/forecast
 *       ?latitude=<lat>&longitude=<lon>
 *       &current=temperature_2m,relative_humidity_2m,weather_code
 *       &timezone=Asia%2FShanghai
 *   JSON: current.temperature_2m (°C),
 *         current.relative_humidity_2m (%RH), current.weather_code (WMO code)
 *
 * TLS: Espressif x509 bundle, enabled by CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
 *   https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.2/api-reference/protocols/esp_crt_bundle.html
 *   esp_http_client_config_t.crt_bundle_attach = esp_crt_bundle_attach
 */

#include "pet_weather.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

#include "pet_config.h"
#include "pet_net.h"

#define HTTP_TIMEOUT_MS         12000
#define HTTP_RESPONSE_MAX       4096

static const char *TAG = "pet_weather";
static int s_temp_c = 0;
static int s_humidity = -1;
static int s_wmo = -1;
static portMUX_TYPE wx_lock=portMUX_INITIALIZER_UNLOCKED;
static int64_t observed=-1;
static bool received;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    static char *buffer = NULL;
    static size_t used = 0;

    switch (evt->event_id) {
    case HTTP_EVENT_ON_CONNECTED:
        received=false;
        used = 0;
        break;
    case HTTP_EVENT_ON_DATA: {
        size_t len = (size_t)evt->data_len;
        if (used + len >= HTTP_RESPONSE_MAX) {
            len = HTTP_RESPONSE_MAX - used - 1;
        }
        if (len == 0) {
            break;
        }
        if (buffer == NULL) {
            buffer = (char *)malloc(HTTP_RESPONSE_MAX);
            if (buffer == NULL) {
                return ESP_ERR_NO_MEM;
            }
        }
        memcpy(buffer + used, evt->data, len);
        used += len;
        buffer[used] = '\0';
        break;
    }
    case HTTP_EVENT_ON_FINISH:
        if (esp_http_client_get_status_code(evt->client)==200 && buffer != NULL && used > 0) {
            cJSON *root = cJSON_Parse(buffer);
            if (root != NULL) {
                cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "current");
                if (cur != NULL && cJSON_IsObject(cur)) {
                    cJSON *t = cJSON_GetObjectItemCaseSensitive(cur, "temperature_2m");
                    cJSON *h = cJSON_GetObjectItemCaseSensitive(cur, "relative_humidity_2m");
                    cJSON *w = cJSON_GetObjectItemCaseSensitive(cur, "weather_code");
                    if (cJSON_IsNumber(t) && cJSON_IsNumber(h) && cJSON_IsNumber(w)) {
                        int64_t now=esp_timer_get_time();
                        portENTER_CRITICAL(&wx_lock);
                        s_temp_c = (int)t->valuedouble;
                        s_humidity = (int)h->valuedouble;
                        s_wmo = (int)w->valuedouble;
                        observed=now;
                        portEXIT_CRITICAL(&wx_lock);
                        received=true;
                        ESP_LOGI(TAG, "weather: %d C, %d%%RH, WMO %d",
                                 s_temp_c, s_humidity, s_wmo);
                    }
                }
                cJSON_Delete(root);
            } else {
                ESP_LOGW(TAG, "weather JSON parse failed");
            }
        }
        free(buffer);
        buffer = NULL;
        used = 0;
        break;
    case HTTP_EVENT_DISCONNECTED:
        free(buffer);buffer=NULL;used=0;
        break;
    default:
        break;
    }
    return ESP_OK;
}

esp_err_t pet_weather_init(void)
{
    /* Wi-Fi itself is managed by pet_net; nothing left to set up here. */
    return ESP_OK;
}

esp_err_t pet_weather_update(void)
{
    if (!pet_net_connected()) {
        return ESP_ERR_INVALID_STATE;
    }

    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m,weather_code&timezone=%s",
             PET_WEATHER_LAT, PET_WEATHER_LON, PET_WEATHER_TZ);

    esp_http_client_config_t http_cfg = {
        .url = url,
        .event_handler = http_event_handler,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_TIMEOUT_MS,
    };
    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    received=false;
    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "HTTP status = %d", esp_http_client_get_status_code(client));
    } else {
        ESP_LOGW(TAG, "HTTP request failed: %s", esp_err_to_name(err));
    }
    esp_http_client_cleanup(client);
    if(err==ESP_OK && !received)return ESP_ERR_INVALID_RESPONSE;
    return err;
}

bool pet_weather_get(int *temp_c, int *humidity_pct, int *wmo_code)
{
    int64_t now=esp_timer_get_time();
    portENTER_CRITICAL(&wx_lock);
    if(!weather_fresh(now,observed)){
        portEXIT_CRITICAL(&wx_lock);return false;
    }
    if (temp_c != NULL) {
        *temp_c = s_temp_c;
    }
    if (humidity_pct != NULL) {
        *humidity_pct = s_humidity;
    }
    if (wmo_code != NULL) {
        *wmo_code = s_wmo;
    }
    portEXIT_CRITICAL(&wx_lock);
    return true;
}
