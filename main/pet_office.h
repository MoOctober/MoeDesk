#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "pet_rtc.h"
#define OFFICE_TASKS 5
#define OFFICE_TEXT 73
#define OFFICE_MAGIC 0x374F4646u
#define OFFICE_TTL 45
typedef struct{
    uint32_t magic;
    char tasks[OFFICE_TASKS][OFFICE_TEXT];
    char meeting[OFFICE_TEXT];
    uint8_t done; /* bit per task */
    uint8_t topic; /* 0 network, 1 Linux, 2 Python */
    uint16_t offset;
} office_config_t;
typedef struct {
    int cpu,ram,disk,rx,tx; /* percent, KiB/s; -1 unknown */
    int gateway_ms,gateway_loss,server_ms,server_loss,dns; /* percentage loss; -1 unconfigured */
} office_metrics_t;
typedef struct {
    office_config_t config;
    office_metrics_t metrics;
    bool fresh;
    int age_s; /* whole seconds since telemetry, -1 before first sample */
    uint32_t revision;
} office_view_t;
esp_err_t office_init(void);
void office_get(office_view_t *out);
bool office_valid(const office_config_t *c);
bool office_same_board(const office_config_t *a,const office_config_t *b);
esp_err_t office_save(const office_config_t *c);
bool office_metrics_valid(const office_metrics_t *m);
bool office_push(const office_metrics_t *m);
