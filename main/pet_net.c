/*
 * Wi-Fi manager: station plus a fallback setup hotspot (see pet_net.h).
 *
 * Software only - no hardware parameters. Everything here is the standard
 * ESP-IDF station / soft-AP flow from
 *   https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/api-guides/wifi.html
 */

#include "pet_net.h"
#include "esp_random.h"

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "pet_config.h"
#include "pet_settings.h"

static const char *TAG = "pet_net";

static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ap_netif;
static SemaphoreHandle_t s_cfg_lock;      /* serialises reconfiguration     */

/* Written by the event loop task, read by everyone. */
static volatile bool s_connected;
static volatile bool s_ever_connected;
static volatile bool s_ap_active;
static volatile int64_t s_last_connect_ms;     /* last time an IP arrived  */
static volatile int64_t s_last_disconnect_ms;

/* Owned by the net task. */
static bool s_wifi_started;
static bool s_has_network;
static int64_t s_boot_ms;
static int64_t s_last_attempt_ms;              /* last esp_wifi_connect()  */

static char s_ap_ssid[33];

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void sta_config(wifi_config_t *sta, const char *ssid, const char *pass)
{
    memset(sta, 0, sizeof(*sta));
    snprintf((char *)sta->sta.ssid, sizeof(sta->sta.ssid), "%s", ssid);
    snprintf((char *)sta->sta.password, sizeof(sta->sta.password), "%s", pass);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id,
                               void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_last_disconnect_ms = now_ms();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_connected = true;
        s_ever_connected = true;
        s_last_connect_ms = now_ms();
        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
        char ip[PET_NET_IP_MAX];
        ESP_LOGI(TAG, "station connected, console at http://%s",
                 esp_ip4addr_ntoa(&event->ip_info.ip, ip, sizeof(ip)));
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        s_ap_active = true;
        ESP_LOGI(TAG, "setup hotspot \"%s\" is up, console at http://192.168.4.1",
                 s_ap_ssid);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STOP) {
        s_ap_active = false;
    }
}

/* Opens the setup hotspot next to whatever the station is doing. */
static void start_ap(void)
{
    wifi_config_t ap = {0};
    size_t len = strlen(s_ap_ssid);
    memcpy(ap.ap.ssid, s_ap_ssid, len);
    ap.ap.ssid_len = (uint8_t)len;
    ap.ap.channel = PET_NET_AP_CHANNEL;
    ap.ap.max_connection = PET_NET_AP_MAX_CONN;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random());
    printf("USB setup only: %s  WPA2: %s\n", s_ap_ssid, (char *)ap.ap.password);
    ap.ap.pmf_cfg.required = false;

    esp_err_t err = esp_wifi_set_mode(s_has_network ? WIFI_MODE_APSTA : WIFI_MODE_AP);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "setup hotspot failed: %s", esp_err_to_name(err));
    }
}

static void net_task(void *arg)
{
    (void)arg;
    pet_settings_t st;
    pet_settings_get(&st);
    s_has_network = st.wifi_ssid[0] != '\0';

    esp_err_t err = ESP_OK;
    if (s_has_network) {
        wifi_config_t sta;
        sta_config(&sta, st.wifi_ssid, st.wifi_pass);
        err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err == ESP_OK) {
            err = esp_wifi_set_config(WIFI_IF_STA, &sta);
        }
    } else {
        ESP_LOGW(TAG, "no network configured: starting the setup hotspot");
        start_ap();
    }
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
        return;
    }
    s_wifi_started = true;
    s_boot_ms = now_ms();
    /* No Wi-Fi power saving: the console has to answer at once. With the
     * default sleep mode the first requests after an idle period were lost
     * and replies took up to half a second (measured on the board). */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    if (s_has_network) {
        esp_wifi_connect();
        s_last_attempt_ms = s_boot_ms;
    }

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(500));
        int64_t now = now_ms();

        xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
        if (s_has_network && !s_connected && !s_ap_active) {
            /* No address for a while (wrong password, router away, or never
             * configured): open the hotspot so the console stays reachable. */
            int64_t without_ip_ms;
            if (s_ever_connected) {
                without_ip_ms = now - s_last_disconnect_ms;
            } else {
                without_ip_ms = now - s_boot_ms;
            }
            if (without_ip_ms >= PET_NET_AP_AFTER_MS) {
                ESP_LOGW(TAG, "no Wi-Fi address for %d s: opening the setup hotspot",
                         (int)(PET_NET_AP_AFTER_MS / 1000));
                start_ap();
            }
        }
        if (s_has_network && !s_connected) {
            /* Retried from here rather than from the event handler so a wrong
             * password cannot spin the radio in a tight loop. */
            int64_t last = s_last_disconnect_ms > s_last_attempt_ms
                               ? s_last_disconnect_ms : s_last_attempt_ms;
            if (now - last >= PET_NET_RETRY_MS) {
                esp_wifi_connect();
                s_last_attempt_ms = now;
            }
        }
        xSemaphoreGive(s_cfg_lock);
    }
}

esp_err_t pet_net_init(void)
{
    s_cfg_lock = xSemaphoreCreateMutex();
    if (s_cfg_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* "MoeDesk-" + the last two bytes of the device address, so several
     * devices never share a hotspot name. */
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "%s%02X%02X", PET_NET_AP_SSID_PREFIX,
             mac[4], mac[5]);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    /* The network is set from pet_settings on every boot; do not also keep a
     * second copy of it in NVS. */
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    BaseType_t ok = xTaskCreate(net_task, "pet_net", 6144, NULL, 3, NULL);
    return (ok == pdPASS) ? ESP_OK : ESP_ERR_NO_MEM;
}

void pet_net_get_status(pet_net_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->started = s_wifi_started;
    out->connected = s_connected;
    out->ap_active = s_ap_active;
    out->has_network = s_has_network;
    strcpy(out->sta_ip, "0.0.0.0");
    strcpy(out->ap_ip, "0.0.0.0");

    pet_settings_t st;
    pet_settings_get(&st);
    snprintf(out->sta_ssid, sizeof(out->sta_ssid), "%s", st.wifi_ssid);

    esp_netif_ip_info_t ip;
    if (s_sta_netif != NULL &&
        esp_netif_get_ip_info(s_sta_netif, &ip) == ESP_OK) {
        esp_ip4addr_ntoa(&ip.ip, out->sta_ip, sizeof(out->sta_ip));
    }
    if (s_ap_active) {
        snprintf(out->ap_ssid, sizeof(out->ap_ssid), "%s", s_ap_ssid);
        if (s_ap_netif != NULL &&
            esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
            esp_ip4addr_ntoa(&ip.ip, out->ap_ip, sizeof(out->ap_ip));
        }
    }
    if (s_connected) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            out->rssi = ap.rssi;
        }
    }
}

bool pet_net_connected(void)
{
    return s_connected;
}

esp_err_t pet_net_set_wifi(const char *ssid, const char *pass, char *ip_out,
                           size_t ip_len)
{
    if (ssid == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = pet_settings_set_wifi(ssid, pass);
    if (err != ESP_OK) {
        return err;
    }

    xSemaphoreTake(s_cfg_lock, portMAX_DELAY);
    wifi_config_t sta;
    sta_config(&sta, ssid, pass != NULL ? pass : "");
    err = esp_wifi_set_mode(s_ap_active ? WIFI_MODE_APSTA : WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    }
    if (err == ESP_OK && !s_wifi_started) {
        err = esp_wifi_start();
        if (err == ESP_OK) {
            s_wifi_started = true;
        }
    }
    if (err == ESP_OK) {
        s_has_network = true;
        s_connected = false;
        esp_wifi_disconnect();
        err = esp_wifi_connect();
        s_last_attempt_ms = now_ms();
    }
    xSemaphoreGive(s_cfg_lock);
    if (err != ESP_OK) {
        return err;
    }

    int64_t deadline = now_ms() + PET_NET_CONNECT_WAIT_MS;
    while (!s_connected && now_ms() < deadline) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!s_connected) {
        return ESP_ERR_TIMEOUT;
    }
    if (ip_out != NULL && ip_len > 0) {
        pet_net_status_t st;
        pet_net_get_status(&st);
        snprintf(ip_out, ip_len, "%s", st.sta_ip);
    }
    return ESP_OK;
}
