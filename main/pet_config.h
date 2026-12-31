#pragma once

/*
 * ============================================================================
 * USER CONFIGURATION (software choices) vs HARDWARE PARAMETERS (sourced)
 * ============================================================================
 * Every hardware value used by this project is fixed in the source files and
 * has an explicit official source (see comments in components/rlcd/rlcd.c and
 * main/pet_rtc.c). The macros below are NOT hardware parameters: they are your
 * personal preferences (Wi-Fi, location, timing thresholds).
 *
 * Weather source: Open-Meteo Forecast API, /v1/forecast, current=temperature_2m,weather_code
 *   https://open-meteo.com/en/docs  (free, no API key, non-commercial use)
 * Change LAT/LON to your own city. Default: Ningbo.
 * ============================================================================
 */

/* Firmware version shown in the web console. */
#define MOEDESK_VERSION     "0.23.0-p11.6"

/* Wi-Fi: the DEFAULT network, used until a different one is saved from the
 * device web console (pet_settings.c keeps the saved one).
 * Leave SSID empty to start without a network: the device then opens its own
 * setup hotspot "MoeDesk-XXXX" and the console is at http://192.168.4.1.
 * NOTE: ESP32-S3 only supports 2.4 GHz; make sure this SSID is 2.4 GHz. */
#define PET_WIFI_SSID      ""
#define PET_WIFI_PASSWORD  ""

/* Open-Meteo location (WGS84) - Ningbo, Zhejiang, China */
#define PET_WEATHER_LAT    29.8683f
#define PET_WEATHER_LON    121.5440f
#define PET_WEATHER_TZ     "Asia%2FShanghai"

/* Weather refresh: Open-Meteo "current" is based on 15-minutely model data. */
#define PET_WEATHER_INTERVAL_MS (15 * 60 * 1000)

/*
 * Time source: after WiFi is up the clock is corrected from NTP and the
 * corrected value is written back into the PCF85063, so the date/day shown on
 * screen is always the real calendar date. Three servers, tried in order; the
 * RTC keeps running on its own when none of them answers.
 * The lwIP client re-syncs automatically every CONFIG_LWIP_SNTP_UPDATE_DELAY
 * (1 h) and every new sync is pushed to the RTC again.
 */
#define PET_NTP_SERVER_1   "ntp.aliyun.com"
#define PET_NTP_SERVER_2   "cn.pool.ntp.org"
#define PET_NTP_SERVER_3   "time.cloudflare.com"

/* China Standard Time, POSIX TZ string (UTC+8, no DST): only used to convert
 * the NTP UTC stamp into the local calendar fields written to the RTC. */
#define PET_TZ_POSIX       "CST-8"

/*
 * RTC initial time. PCF85063 stores a 2-digit year (0..99), so 26 means 2026.
 * Set PET_RTC_SET_AT_BOOT to 1 ONCE to write the values below, then set back to 0
 * (otherwise every reboot will reset the clock).
 */
#define PET_RTC_SET_AT_BOOT 0
#define PET_RTC_INIT_YEAR   26
#define PET_RTC_INIT_MONTH  12
#define PET_RTC_INIT_DAY    10
#define PET_RTC_INIT_HOUR   15
#define PET_RTC_INIT_MIN    39
#define PET_RTC_INIT_SEC    0

/* AI service (OpenAI-compatible REST API). Defaults only - the web console
 * stores the real values; the API key is never compiled into the firmware.
 * ESP32-S3 only supports TLS, so the URL must start with https:// */
#define PET_AI_BASE_URL     "https://api.deepseek.com"
#define PET_AI_MODEL        "deepseek-chat"

/* Setup hotspot (software choice, no hardware parameter involved):
 * opened when no network is configured or the configured one does not
 * connect for PET_NET_AP_AFTER_MS. Temporary WPA2 network; the console itself is
 * protected by the management password. */
#define PET_NET_AP_SSID_PREFIX   "MoeDesk-"
#define PET_NET_AP_CHANNEL       1
#define PET_NET_AP_MAX_CONN      2
#define PET_NET_AP_AFTER_MS      (20 * 1000)
#define PET_NET_RETRY_MS         (8 * 1000)
#define PET_NET_CONNECT_WAIT_MS  (12 * 1000)

/* UI timing (software) */
#define PET_TICK_MS        1000

/* KEY button timing (software thresholds, not hardware) */
#define PET_KEY_SAMPLE_MS  5
#define PET_KEY_SHORT_MS   1000
#define PET_KEY_LONG_MS    1500
#define PET_KEY_DEBOUNCE_MS 20

/* Quotes and Chinese labels are configured in content_config.h */
