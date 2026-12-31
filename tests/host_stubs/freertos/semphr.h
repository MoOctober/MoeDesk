#pragma once
typedef void *SemaphoreHandle_t;
#define portMAX_DELAY 0xffffffffu
#define xSemaphoreCreateMutex() ((void*)1)
static inline int xSemaphoreTake(SemaphoreHandle_t m,unsigned t){(void)m;(void)t;return 1;}
#define xSemaphoreGive(m) ((void)(m))
