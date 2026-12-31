/*
 * PCF85063 RTC access.
 *
 * Hardware parameters and their official sources:
 *  - I2C pins SDA=GPIO13, SCL=GPIO14:
 *      official repo examples/esp-idf/11_U8G2_Test/main/user_config.h
 *  - I2C address 0x51 (7-bit, binary 1010001):
 *      docs.waveshare.net/ESP32-S3-RLCD-4.2/ESP-IDF/ -> Rtc_Setup(&I2cbus,0x51)
 *      NXP PCF85063A datasheet section 9.5.1 / Table 39 (slave address 1010001)
 *  - I2C bus config (clk source, glitch=7, internal pull-up enabled, 300 kHz RTC
 *    device): official repo examples/esp-idf/04_I2C_PCF85063/components/port_bsp/
 *      i2c_bsp.cpp and i2c_equipment.cpp
 *  - Registers: Seconds=04h .. Years=0Ah in BCD, weekday 0=Sunday..6=Saturday:
 *      NXP PCF85063A datasheet Table 5 / 19-28 (official Waveshare resource page)
 *  - All seven time registers must be read/written in one single access:
 *      NXP PCF85063A datasheet section 8.4
 */

#include "pet_rtc.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

#define RTC_I2C_PORT      I2C_NUM_0
#define RTC_SDA_PIN       GPIO_NUM_13
#define RTC_SCL_PIN       GPIO_NUM_14
#define RTC_ADDR          0x51
#define RTC_SPEED_HZ      300000
#define RTC_TIMEOUT_MS    1000

#define REG_CONTROL_1     0x00
#define REG_SECONDS       0x04
#define REG_YEARS         0x0A

static const char *TAG = "pet_rtc";
static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static bool s_os_warned = false;

static uint8_t to_bcd(uint8_t v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static uint8_t from_bcd(uint8_t v)
{
    return (uint8_t)(((v >> 4) * 10) + (v & 0x0F));
}

/* Zeller congruence -> PCF85063 weekday (0=Sunday .. 6=Saturday) */
static uint8_t weekday_from_date(uint8_t year2, uint8_t mon, uint8_t day)
{
    int y = 2000 + year2;
    int m = mon;
    if (m < 3) {
        m += 12;
        y--;
    }
    int K = y % 100;
    int J = y / 100;
    int h = (day + (13 * (m + 1)) / 5 + K + K / 4 + J / 4 + 5 * J) % 7;
    return (uint8_t)(h == 0 ? 6 : h - 1);
}

esp_err_t pet_rtc_init(void)
{
    if (s_dev != NULL) {
        return ESP_OK;
    }

    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = RTC_I2C_PORT,
        .scl_io_num = RTC_SCL_PIN,
        .sda_io_num = RTC_SDA_PIN,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_bus));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = RTC_ADDR,
        .scl_speed_hz = RTC_SPEED_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "add device failed: %s", esp_err_to_name(err));
        return err;
    }

    /* 24-hour mode: Control_1 bit 12_24 = 0 (datasheet section 8.2.1). */
    const uint8_t ctrl = 0x00;
    uint8_t ctrl_buf[2] = {REG_CONTROL_1, ctrl};
    err = i2c_master_transmit(s_dev, ctrl_buf, sizeof(ctrl_buf),
                              pdMS_TO_TICKS(RTC_TIMEOUT_MS));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Control_1 write failed: %s", esp_err_to_name(err));
    }
    return ESP_OK;
}

/* One 7-register burst. The PCF85063 increments its counters asynchronously;
 * a burst that straddles a second boundary can return e.g. new SECONDS with
 * old MINUTES. The datasheet (8.4) requires one single access; we additionally
 * read twice and only accept a snapshot whose seconds agree, so a displayed
 * ":59 -> :00" can never show the wrong minute. */
static esp_err_t rtc_burst(uint8_t *data)
{
    uint8_t reg = REG_SECONDS;
    ESP_ERROR_CHECK(i2c_master_bus_wait_all_done(s_bus, pdMS_TO_TICKS(RTC_TIMEOUT_MS)));
    return i2c_master_transmit_receive(s_dev, &reg, 1, data, 7,
                                       pdMS_TO_TICKS(RTC_TIMEOUT_MS));
}

esp_err_t pet_rtc_read(pet_time_t *out)
{
    if (out == NULL || s_dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t a[7] = {0};
    uint8_t b[7] = {0};
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 4; attempt++) {
        err = rtc_burst(a);
        if (err != ESP_OK) {
            return err;
        }
        err = rtc_burst(b);
        if (err != ESP_OK) {
            return err;
        }
        /* Mask OS (bit 7 of SECONDS) BEFORE comparing/converting BCD. */
        if ((a[0] & 0x7F) == (b[0] & 0x7F)) {
            err = ESP_OK;
            break;
        }
    }
    if (err != ESP_OK) {
        return ESP_ERR_TIMEOUT;
    }
    if (b[0] & 0x80) {
        /* The OS flag latches when the oscillator was ever stopped (first power
         * up / battery swap). If the stored time still decodes to a sane date we
         * keep it and clear the flag once - otherwise every single read would
         * warn, which floods the serial log at 1 Hz. */
        uint8_t y = from_bcd(b[6]);
        uint8_t mo = from_bcd(b[5]);
        uint8_t dy = from_bcd(b[3]);
        uint8_t hh = from_bcd(b[2]);
        if (y <= 99 && mo >= 1 && mo <= 12 && dy >= 1 && dy <= 31 && hh < 24) {
            uint8_t w[2] = {REG_SECONDS, (uint8_t)(b[0] & 0x7F)};
            ESP_ERROR_CHECK(i2c_master_bus_wait_all_done(
                s_bus, pdMS_TO_TICKS(RTC_TIMEOUT_MS)));
            if (i2c_master_transmit(s_dev, w, sizeof(w),
                                    pdMS_TO_TICKS(RTC_TIMEOUT_MS)) == ESP_OK) {
                ESP_LOGI(TAG, "cleared RTC OS flag, keeping %02d/%02d/%02d %02d:%02d",
                         y, mo, dy, hh, from_bcd(b[1]));
            }
        } else if (!s_os_warned) {
            ESP_LOGW(TAG, "RTC oscillator stop flag set - time may be invalid");
            s_os_warned = true;
        }
    }
    /* Reject malformed BCD rather than showing a nonsense time. */
    for (int i = 0; i < 7; i++) {
        if (i == 4) {  /* weekday is a plain 0..6 value */
            continue;
        }
        uint8_t v = (i == 0) ? (uint8_t)(b[i] & 0x7F) : b[i];
        if (((v >> 4) > 9) || ((v & 0x0F) > 9)) {
            ESP_LOGW(TAG, "RTC BCD invalid at reg %d: 0x%02X", 0x04 + i, b[i]);
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    out->sec  = from_bcd((uint8_t)(b[0] & 0x7F));
    out->min  = from_bcd(b[1]);
    out->hour = from_bcd(b[2]);                   /* 24-hour mode */
    out->day  = from_bcd(b[3]);
    out->wday = (uint8_t)(b[4] & 0x07);
    out->mon  = from_bcd(b[5]);
    out->year = from_bcd(b[6]);
    if (out->sec == 0) {
        ESP_LOGI(TAG, "RTC %02d/%02d/%02d %02d:%02d:00 wday=%d",
                 out->year, out->mon, out->day, out->hour, out->min, out->wday);
    }
    return ESP_OK;
}

esp_err_t pet_rtc_set(uint8_t year, uint8_t mon, uint8_t day,
                      uint8_t hour, uint8_t min, uint8_t sec)
{
    if (s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Datasheet 8.4: seconds-through-years must be written in one single access. */
    uint8_t buf[8] = {
        REG_SECONDS,
        (uint8_t)(to_bcd(sec) & 0x7F),  /* OS = 0: oscillator running */
        to_bcd(min),
        to_bcd(hour),
        to_bcd(day),
        weekday_from_date(year, mon, day),
        to_bcd(mon),
        to_bcd(year),
    };
    ESP_ERROR_CHECK(i2c_master_bus_wait_all_done(s_bus, pdMS_TO_TICKS(RTC_TIMEOUT_MS)));
    return i2c_master_transmit(s_dev, buf, sizeof(buf), pdMS_TO_TICKS(RTC_TIMEOUT_MS));
}
