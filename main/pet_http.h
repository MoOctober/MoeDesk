#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * REST API of the device web console plus the console page itself, served by
 * the ESP-IDF HTTP server on the device's own address (see pet_net.h).
 *
 * Security model (design document, section 5.4):
 *   - reachable from the local network only; nothing is forwarded anywhere
 *   - after the management password has been set, every /api request except
 *     GET /api/auth must carry it in the "X-MoeDesk-Password" header
 *   - the AI API key and the Wi-Fi password are write-only: no response,
 *     log line or page source ever contains them
 */

/* Starts the server. Call after pet_net_init(); it answers on every address
 * the device owns, so it also works while the network is still connecting. */
esp_err_t pet_http_start(void);

#ifdef __cplusplus
}
#endif
