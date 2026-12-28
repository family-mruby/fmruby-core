// Machine code in PSRAM on the ESP32-P4 and the ESP32-S3. The addresses and
// the caches are mruby-pico-aot's (ports/esp32).
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nlib_exec.h"
#include "nlib_image.h"
#include "paot_esp32.h"

#define PAGE 4096

static size_t lines(size_t size)
{
    return (size + PAOT_ESP32_CODE_ALIGN - 1) & ~(size_t)(PAOT_ESP32_CODE_ALIGN - 1);
}

uint16_t nlib_exec_cpu(void)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return NLIB_CPU_ESP32P4;
#elif CONFIG_IDF_TARGET_ESP32S3
    return NLIB_CPU_ESP32S3;
#else
    return NLIB_CPU_NONE;
#endif
}

uint8_t *nlib_exec_alloc(size_t size, const uint8_t **runs)
{
    uint8_t *code = heap_caps_aligned_alloc(PAGE, lines(size), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!code) return NULL;
    *runs = paot_esp32_code_runs_at(code, lines(size));
    if (*runs) return code;
    heap_caps_free(code);
    return NULL;
}

bool nlib_exec_ready(uint8_t *code, size_t size)
{
    return paot_esp32_code_ready(code, lines(size));
}

void nlib_exec_free(uint8_t *code, size_t size)
{
    (void)size;
    heap_caps_free(code);
}

size_t nlib_exec_stack_left(void)
{
    // The compile stack moves this bound along (main/app/fmrb_compile_stack.c)
    const uint8_t *low = (const uint8_t *)pxTaskGetStackStart(NULL);
    const uint8_t *here = __builtin_frame_address(0);
    return here > low ? (size_t)(here - low) : 0;
}
