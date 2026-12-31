/* PC stand-in for freertos/task.h, used only by tests/web_parity.c. */
#pragma once
static inline void vTaskDelay(int ticks) { (void)ticks; }

typedef void *TaskHandle_t;
#define pdTRUE 1
#define pdPASS 1
#define xTaskNotifyGive(t) ((void)(t))
int ulTaskNotifyTake(int clear,int ticks);
int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int priority,TaskHandle_t *out);
