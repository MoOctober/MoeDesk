#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Wi-Fi manager for the device web console.
 *
 *   network configured and it connects -> station mode, console at the
 *                                         device's address on that network
 *   no network, or it does not connect   -> the device also opens a WPA2
 *                                         setup hotspot "MoeDesk-XXXX"
 *                                         (console at http://192.168.4.1)
 *
 * The hotspot stays on until the next reboot once it has been opened.
 */

#define PET_NET_IP_MAX   16      /* "255.255.255.255" + NUL */

typedef struct {
    bool started;
    bool connected;              /* the station has an IP address           */
    bool ap_active;              /* the setup hotspot is running            */
    bool has_network;            /* a network is configured                 */
    char sta_ssid[33];           /* configured network name, "" when none   */
    int8_t rssi;                 /* dBm, 0 when not connected               */
    char sta_ip[PET_NET_IP_MAX]; /* "0.0.0.0" when not connected            */
    char ap_ssid[33];            /* "" while the hotspot is off             */
    char ap_ip[PET_NET_IP_MAX];  /* "0.0.0.0" while the hotspot is off      */
} pet_net_status_t;

/* Initialises the Wi-Fi driver and starts connecting in the background.
 * nvs_flash_init() and pet_settings_init() must have been called first. */
esp_err_t pet_net_init(void);

void pet_net_get_status(pet_net_status_t *out);
bool pet_net_connected(void);

/*
 * Switches to another network: saves it, connects and waits until the device
 * has an address. On success `ip_out` receives that address.
 * Returns ESP_ERR_TIMEOUT when the network did not connect in time; the
 * settings are kept so the device keeps retrying.
 * The values must already have passed pet_settings_check_wifi().
 */
esp_err_t pet_net_set_wifi(const char *ssid, const char *pass,
                           char *ip_out, size_t ip_len);

#ifdef __cplusplus
}
#endif
