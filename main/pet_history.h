#pragma once
#include "pet_office.h"
#define HISTORY_WINDOW 60
typedef struct {uint32_t date;unsigned minute;office_metrics_t metrics;} monitor_row_t;
typedef struct {bool enabled;uint32_t failures;unsigned count;monitor_row_t rows[HISTORY_WINDOW];} monitor_history_t;
esp_err_t history_start(void);
esp_err_t history_enable(bool enabled);
void history_get(monitor_history_t *out);
