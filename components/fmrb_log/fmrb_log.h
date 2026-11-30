#pragma once

// Logging front-end for all targets. The FMRB_LOG* macros are the project
// convention; shared code includes THIS header (or fmrb_log_port.h for the
// rare ESP_LOG-only user), never esp_log.h directly (doc/archive/idf_seam/). The
// platform backend lives in fmrb_log_port.h (fmrb_common).

#include "fmrb_log_port.h"
#include "fmrb_log_buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One FMRB_LOG line: formatted once, sent to the console (when the call
 * site's LOG_LOCAL_LEVEL, local_on, and the runtime tag level allow it) and
 * to the log buffer (E/W/I always, D at the buffer's D level).
 */
void fmrb_log_write(esp_log_level_t level, int local_on, const char *tag, const char *format, ...)
    FMRB_LOG_PORT_FORMAT_ATTR(4, 5);

#ifdef __cplusplus
}
#endif

#define FMRB_LOGE(tag, format, ...) do { \
    fmrb_log_write(ESP_LOG_ERROR, FMRB_LOG_PORT_LOCAL_ON(ESP_LOG_ERROR), tag, format, ##__VA_ARGS__); \
} while(0)

#define FMRB_LOGW(tag, format, ...) do { \
    fmrb_log_write(ESP_LOG_WARN, FMRB_LOG_PORT_LOCAL_ON(ESP_LOG_WARN), tag, format, ##__VA_ARGS__); \
} while(0)

#define FMRB_LOGI(tag, format, ...) do { \
    fmrb_log_write(ESP_LOG_INFO, FMRB_LOG_PORT_LOCAL_ON(ESP_LOG_INFO), tag, format, ##__VA_ARGS__); \
} while(0)

#define FMRB_LOGD(tag, format, ...) do { \
    fmrb_log_write(ESP_LOG_DEBUG, FMRB_LOG_PORT_LOCAL_ON(ESP_LOG_DEBUG), tag, format, ##__VA_ARGS__); \
} while(0)

#define FMRB_LOGV(tag, format, ...) ESP_LOGV(tag, format, ##__VA_ARGS__)

// Log level constants (matching ESP-IDF)
#define FMRB_LOG_NONE    ESP_LOG_NONE
#define FMRB_LOG_ERROR   ESP_LOG_ERROR
#define FMRB_LOG_WARN    ESP_LOG_WARN
#define FMRB_LOG_INFO    ESP_LOG_INFO
#define FMRB_LOG_DEBUG   ESP_LOG_DEBUG
#define FMRB_LOG_VERBOSE ESP_LOG_VERBOSE

// Log level management functions
#define fmrb_log_level_set(tag, level) esp_log_level_set(tag, level)
#define fmrb_disable_log()   esp_log_level_set("*", ESP_LOG_NONE)
#define fmrb_set_log_level_info()   esp_log_level_set("*", ESP_LOG_INFO)
#define fmrb_set_log_level_debug()   esp_log_level_set("*", ESP_LOG_DEBUG)
