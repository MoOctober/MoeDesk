/* PC stand-in for driver/gpio.h, used only by tests/web_parity.c. */
#pragma once
enum { GPIO_NUM_5 = 5, GPIO_NUM_11 = 11, GPIO_NUM_12 = 12, GPIO_NUM_40 = 40, GPIO_NUM_41 = 41 };
enum { GPIO_MODE_OUTPUT, GPIO_PULLUP_ENABLE, GPIO_PULLDOWN_DISABLE, GPIO_INTR_DISABLE };
typedef struct {
    unsigned long long pin_bit_mask;
    int mode, pull_up_en, pull_down_en, intr_type;
} gpio_config_t;
static inline int gpio_set_level(int pin, int level) { (void)pin; (void)level; return 0; }
static inline int gpio_config(const gpio_config_t *cfg) { (void)cfg; return 0; }
