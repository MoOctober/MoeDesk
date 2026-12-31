/*
 * 18650 battery monitor.
 *
 * Hardware parameters copied from Waveshare official ESP-IDF example
 * examples/esp-idf/03_ADC_Test/components/port_bsp/adc_bsp.cpp:
 *   ADC1, channel 3 (GPIO4 on ESP32-S3), 12 bit, ADC_ATTEN_DB_12,
 *   curve-fitting calibration, divider ratio 3 (vol = calibrated_mV * 3 / 1000).
 *   Level mapping: <3.00V -> 0%, >4.12V -> 100%, linear in between.
 *
 * The official schematic does not route the charger STAT pin to a documented
 * GPIO, so "state" below is derived from the measured voltage (LOW / OK /
 * FULL); no charging/discharging pin is guessed.
 */

#include "pet_battery.h"

#include "esp_log.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"

#define BATT_ADC_UNIT   ADC_UNIT_1
#define BATT_ADC_CHAN   ADC_CHANNEL_3   /* GPIO4, BAT_ADC */

static const char *TAG = "pet_battery";
static adc_oneshot_unit_handle_t s_adc = NULL;
static adc_cali_handle_t s_cali = NULL;

esp_err_t pet_battery_init(void)
{
    if (s_adc != NULL) {
        return ESP_OK;
    }

    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = BATT_ADC_UNIT,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    esp_err_t err = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ADC calibration unavailable: %s; using raw approximation",
                 esp_err_to_name(err));
    }

    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BATT_ADC_UNIT,
    };
    err = adc_oneshot_new_unit(&unit_cfg, &s_adc);
    if (err != ESP_OK) {
        return err;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = ADC_ATTEN_DB_12,
    };
    err = adc_oneshot_config_channel(s_adc, BATT_ADC_CHAN, &chan_cfg);
    if (err != ESP_OK) {
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return err;
    }
    return ESP_OK;
}

pet_battery_t pet_battery_read(void)
{
    pet_battery_t out = {false, 0, 0};
    if (s_adc == NULL) {
        return out;
    }

    /* Average 4 samples to tame the 1-bit display's slow refresh and ADC noise. */
    int mv_sum = 0;
    int samples = 0;
    for (int i = 0; i < 4; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_adc, BATT_ADC_CHAN, &raw) != ESP_OK) {
            continue;
        }
        int mv = 0;
        if (s_cali != NULL &&
            adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) {
            mv_sum += mv;
        } else {
            /* 12-bit, 12dB attenuation: ~3100 mV full scale. */
            mv_sum += (int)(((uint32_t)raw * 3100) / 4095);
        }
        samples++;
    }
    if (samples == 0) {
        return out;
    }

    int pin_mv = mv_sum / samples;
    int voltage_mv = pin_mv * 3;   /* official 1:3 divider */
    out.valid = true;
    out.voltage_mv = voltage_mv;

    if (voltage_mv < 3000) {
        out.percent = 0;
    } else if (voltage_mv > 4120) {
        out.percent = 100;
    } else {
        out.percent = (uint8_t)(((voltage_mv - 3000) * 100) / 1120);
    }
    return out;
}
