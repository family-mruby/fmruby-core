/* Stand-ins for what main/app/fmrb_app_native.c has around it on the board */
#pragma once
#include <mruby.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FMRB_PICO_AOT 1
#define CONFIG_IDF_TARGET_ESP32P4 1
#define SOC_MMU_DI_VADDR_SHARED 1
#define FMRB_EXT_RAM_BSS_ATTR
#define FMRB_MAX_APPS 2
#define FMRB_MAX_PATH_LEN 256

typedef enum { FMRB_LOAD_MODE_FILE, FMRB_LOAD_MODE_BYTECODE } fmrb_load_mode_t;
typedef struct {
    int app_id;
    uint32_t gen;
    const char *app_name;
    char filepath[FMRB_MAX_PATH_LEN];
    bool movable;
    volatile bool should_exit;
    fmrb_load_mode_t load_mode;
    mrb_state *mrb;
} fmrb_app_task_context_t;
fmrb_app_task_context_t *fmrb_current(void);

void log_out(const char *tag, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define FMRB_LOGI(tag, ...) log_out(tag, __VA_ARGS__)
#define FMRB_LOGW(tag, ...) log_out(tag, __VA_ARGS__)
#define fmrb_snprintf snprintf

typedef struct { int none; } fmrb_app_meta_t;
static inline bool fmrb_app_meta_load(const char *p, fmrb_app_meta_t *m) { (void)p; m->none = 0; return true; }
static inline const void *fmrb_app_meta_table(fmrb_app_meta_t *m, const char *k) { (void)k; return m; }
static inline void fmrb_app_meta_free(fmrb_app_meta_t *m) { (void)m; }
const char *fmrb_toml_get_string(const void *t, const char *k, const char *none);

static inline uint64_t fmrb_hal_time_get_us(void) { return 0; }
static inline void fmrb_task_delay(int n) { (void)n; }
static inline void *pxTaskGetStackStart(void *t) { return t; }
static inline bool esp_ptr_external_ram(const void *p) { (void)p; return false; }
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *p, uint32_t n);

#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
void *heap_caps_realloc(void *p, size_t n, int caps);
void heap_caps_free(void *p);

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_CACHE_MSYNC_FLAG_DIR_C2M 1
#define ESP_CACHE_MSYNC_FLAG_DIR_M2C 2
#define ESP_CACHE_MSYNC_FLAG_TYPE_INST 4
esp_err_t esp_cache_msync(void *p, size_t n, int flags);
