// What main/app/fmrb_compile_stack.c takes from FreeRTOS, ESP-IDF, mruby and
// the firmware, for one task without a scheduler (stack.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONFIG_ESP_SYSTEM_HW_STACK_GUARD 1
#define CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK 1

typedef struct { void *pxDummy6, *pxDummy8; } StaticTask_t;
typedef StaticTask_t *TaskHandle_t;
typedef struct { TaskHandle_t holder; } *SemaphoreHandle_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
#define pdTRUE 1
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(ms) (ms)
#define portSET_INTERRUPT_MASK_FROM_ISR() 0
#define portCLEAR_INTERRUPT_MASK_FROM_ISR(m) (void)(m)
TaskHandle_t xTaskGetCurrentTaskHandle(void);
uint8_t *pxTaskGetStackStart(TaskHandle_t t);
void vPortSetStackWatchpoint(void *p);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t m, TickType_t ticks);
int xSemaphoreGive(SemaphoreHandle_t m);
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t m);

typedef struct mrb_state { struct mrb_jmpbuf *jmp; } mrb_state;

#define FMRB_EXT_RAM_BSS_ATTR
#define FMRB_LOGI(tag, ...) (void)(tag)
#define FMRB_LOGW(tag, ...) (void)(tag)
void *fmrb_sys_malloc(size_t n);
