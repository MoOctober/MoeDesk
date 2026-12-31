/*
 * KEY button handling.
 *
 * Hardware source (no guessing):
 *   KEY = GPIO18, active LOW, internal pull-up, 5 ms polling tick:
 *   official repo examples/esp-idf/07_Audio_Test/components/port_bsp/button_bsp.c
 *     #define GP18_KEY_PIN 18
 *     #define GP18_Active 0
 *     gpio_conf.pull_up_en = GPIO_PULLUP_ENABLE
 *     esp_timer_start_periodic(clock_tick_timer, 1000 * 5)
 *
 * The short/long thresholds in pet_config.h are software choices, not hardware.
 */

#include "pet_button.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

#include "pet_config.h"

#define KEY_PIN GPIO_NUM_18

static const char *TAG = "pet_button";
static pet_key_cb_t s_short_cb = NULL;
static pet_key_cb_t s_long_cb = NULL;
static void *s_cb_arg = NULL;

static void key_task(void *arg)
{
    (void)arg;
    bool raw_pressed = false;
    bool stable_pressed = false;
    bool candidate = false;
    uint32_t candidate_ms = 0;
    uint32_t press_start_ms = 0;
    const TickType_t step = pdMS_TO_TICKS(PET_KEY_SAMPLE_MS);

    while (1) {
        raw_pressed = (gpio_get_level(KEY_PIN) == 0);

        if (raw_pressed != candidate) {
            candidate = raw_pressed;
            candidate_ms = 0;
        } else {
            candidate_ms += PET_KEY_SAMPLE_MS;
        }

        if (candidate_ms >= PET_KEY_DEBOUNCE_MS && candidate != stable_pressed) {
            stable_pressed = candidate;
            if (stable_pressed) {
                press_start_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
            } else {
                uint32_t held_ms = xTaskGetTickCount() * portTICK_PERIOD_MS - press_start_ms;
                if (held_ms >= PET_KEY_LONG_MS) {
                    if (s_long_cb != NULL) {
                        s_long_cb(s_cb_arg);
                    }
                } else if (held_ms >= PET_KEY_DEBOUNCE_MS) {
                    if (s_short_cb != NULL) {
                        s_short_cb(s_cb_arg);
                    }
                }
            }
        }
        vTaskDelay(step);
    }
}

esp_err_t pet_button_init(pet_key_cb_t short_cb, pet_key_cb_t long_cb, void *arg)
{
    s_short_cb = short_cb;
    s_long_cb = long_cb;
    s_cb_arg = arg;

    gpio_config_t conf = {
        .pin_bit_mask = (1ULL << KEY_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&conf);
    if (err != ESP_OK) {
        return err;
    }

    xTaskCreate(key_task, "pet_key", 2048, NULL, 3, NULL);
    ESP_LOGI(TAG, "KEY initialized on GPIO18");
    return ESP_OK;
}
