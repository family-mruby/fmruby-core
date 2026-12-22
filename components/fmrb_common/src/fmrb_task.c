#include <stdbool.h>
#include <string.h>
#include "fmrb_task_config.h"
#include "fmrb_rtos.h"
#include "fmrb_log_port.h"
#include "fmrb_attr.h"
#include "esp_heap_caps.h"

static const char *TAG = "fmrb_task";

// Task monitor registry. The `name` field is a private copy because the
// caller often passes a pointer to a per-app context buffer that gets
// overwritten when the slot is reused.
#define TASK_ENTRY_NAME_MAX 16

typedef struct {
    TaskHandle_t handle;
    char         name[TASK_ENTRY_NAME_MAX];
    uint32_t     stack_size;  // requested size in bytes
    uint32_t     flags;
    UBaseType_t  priority;
    uint8_t      active;
} task_entry_t;

FMRB_EXT_RAM_BSS_ATTR static task_entry_t s_tasks[FMRB_TASK_MONITOR_MAX];
static int s_task_count = 0;

static void register_task(TaskHandle_t handle, const char *name,
                          uint32_t stack_size, UBaseType_t prio, uint32_t flags)
{
    if (s_task_count >= FMRB_TASK_MONITOR_MAX) {
        FMRB_CONSOLE_LOGW(TAG, "Task monitor full, cannot register '%s'", name);
        return;
    }
    task_entry_t *e = &s_tasks[s_task_count++];
    e->handle = handle;
    strncpy(e->name, name ? name : "", sizeof(e->name) - 1);
    e->name[sizeof(e->name) - 1] = '\0';
    e->stack_size = stack_size;
    e->flags = flags;
    e->priority = prio;
    e->active = 1;
}

static void unregister_task(TaskHandle_t handle)
{
    // Remove the entry entirely (shift remaining entries down) so dumps
    // show only currently-tracked tasks. FreeRTOS reuses freed TCB
    // addresses, so a stale handle value can match a later-registered task;
    // we still verify `active` defensively.
    for (int i = 0; i < s_task_count; i++) {
        if (s_tasks[i].active && s_tasks[i].handle == handle) {
            for (int j = i; j < s_task_count - 1; j++) {
                s_tasks[j] = s_tasks[j + 1];
            }
            s_task_count--;
            return;
        }
    }
}

fmrb_base_type_t fmrb_task_create_ex(
    TaskFunction_t fn, const char *name, uint32_t stack,
    void *param, UBaseType_t prio, TaskHandle_t *handle,
    uint32_t flags)
{
    fmrb_base_type_t ret;

#ifndef CONFIG_IDF_TARGET_LINUX
    if (flags & FMRB_TASK_FLAG_PSRAM) {
        ret = xTaskCreateWithCaps(fn, name, stack, param, prio, handle, MALLOC_CAP_SPIRAM);
    } else if (flags & (FMRB_TASK_FLAG_PINNED_0 | FMRB_TASK_FLAG_PINNED_1)) {
        int core = (flags & FMRB_TASK_FLAG_PINNED_1) ? 1 : 0;
        ret = xTaskCreatePinnedToCore(fn, name, stack, param, prio, handle, core);
    } else {
        ret = xTaskCreate(fn, name, stack, param, prio, handle);
    }
#else
    (void)flags;
    ret = xTaskCreate(fn, name, stack, param, prio, handle);
#endif

    if (ret == pdPASS && handle && *handle) {
        register_task(*handle, name, stack * sizeof(StackType_t), prio, flags);
    }
    return ret;
}

void fmrb_task_delete_ex(TaskHandle_t handle)
{
    TaskHandle_t target = handle ? handle : xTaskGetCurrentTaskHandle();
#ifndef CONFIG_IDF_TARGET_LINUX
    // A PSRAM-stack task was created WithCaps (its TCB and stack are static
    // buffers), and only vTaskDeleteWithCaps frees them; a plain vTaskDelete
    // would leak the TCB in internal RAM. It handles a task deleting itself.
    bool with_caps = false;
    for (int i = 0; i < s_task_count; i++) {
        if (s_tasks[i].active && s_tasks[i].handle == target) {
            with_caps = (s_tasks[i].flags & FMRB_TASK_FLAG_PSRAM) != 0;
            break;
        }
    }
    unregister_task(target);
    if (with_caps) {
        vTaskDeleteWithCaps(handle);
        return;
    }
#else
    unregister_task(target);
#endif
    vTaskDelete(handle);
}

int fmrb_task_get_status_list(fmrb_task_info_t *out, int max_count)
{
    int count = 0;
    for (int i = 0; i < s_task_count && count < max_count; i++) {
        task_entry_t *e = &s_tasks[i];
        fmrb_task_info_t *info = &out[count];
        info->name = e->name;
        info->handle = e->handle;
        info->flags = e->flags;
        info->stack_size = e->stack_size;
        info->priority = e->priority;
        info->active = e->active;
        info->stack_free = 0;
        if (e->active && e->handle) {
#ifndef CONFIG_IDF_TARGET_LINUX
            eTaskState st = eTaskGetState(e->handle);
            if (st != eDeleted && st != eInvalid) {
                info->stack_free = (uint32_t)(uxTaskGetStackHighWaterMark(e->handle) * sizeof(StackType_t));
            } else {
                info->active = 0;  // hint to caller: this entry is stale
            }
#else
            info->stack_free = (uint32_t)(uxTaskGetStackHighWaterMark(e->handle) * sizeof(StackType_t));
#endif
        }
        count++;
    }
    return count;
}

void fmrb_task_dump_status(void)
{
    FMRB_CONSOLE_LOGI(TAG, "--- Task Status (%d tracked) ---", s_task_count);
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    FMRB_CONSOLE_LOGI(TAG, "%-16s %s %4s %5s %5s %-5s %s",
             "Name", "Act", "Core", "Stack", "Free", "Mem", "Pin");
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    for (int i = 0; i < s_task_count; i++) {
        task_entry_t *e = &s_tasks[i];
        uint32_t free_bytes = 0;
        int core = -1;
        bool active = e->active;
        if (active && e->handle) {
#ifndef CONFIG_IDF_TARGET_LINUX
            // Defend against stale handles: skip stack/affinity probes if
            // FreeRTOS already considers the task deleted/invalid. Should not
            // happen now that unregister_task skips inactive duplicates, but
            // belt-and-braces against any future regression.
            eTaskState st = eTaskGetState(e->handle);
            if (st == eDeleted || st == eInvalid) {
                active = false;
            } else {
                free_bytes = (uint32_t)(uxTaskGetStackHighWaterMark(e->handle) * sizeof(StackType_t));
                core = xTaskGetAffinity(e->handle);  // -1 (0x7FFFFFFF) = no affinity
                if (core == 0x7FFFFFFF) core = -1;
            }
#else
            free_bytes = (uint32_t)(uxTaskGetStackHighWaterMark(e->handle) * sizeof(StackType_t));
#endif
        }
        const char *mem_str = (e->flags & FMRB_TASK_FLAG_PSRAM) ? "PSRAM" : "IRAM";
        const char *pin_str = (e->flags & FMRB_TASK_FLAG_PINNED_0) ? "PIN0" :
                              (e->flags & FMRB_TASK_FLAG_PINNED_1) ? "PIN1" : "ANY";
        char core_str[4];
        if (core >= 0) {
            core_str[0] = '0' + core;
            core_str[1] = '\0';
        } else {
            core_str[0] = '-';
            core_str[1] = '\0';
        }
        FMRB_CONSOLE_LOGI(TAG, "%-16s %3s %4s %5u %5u %-5s %s",
                 e->name,
                 active ? "Y" : "N",
                 core_str,
                 (unsigned)e->stack_size,
                 (unsigned)free_bytes,
                 mem_str,
                 pin_str);
        fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    }
    FMRB_CONSOLE_LOGI(TAG, "IRAM free: %u bytes, PSRAM free: %u bytes",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    FMRB_CONSOLE_LOGI(TAG, "--------------------------------");
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
}
