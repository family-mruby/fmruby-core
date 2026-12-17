/* Host stand-in for fmrb_log.h: errors to stderr, the rest dropped. */
#pragma once
#include <stdio.h>
#define FMRB_LOGE(tag, fmt, ...) fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__)
#define FMRB_LOGW(tag, fmt, ...) ((void)(tag))
#define FMRB_LOGI(tag, fmt, ...) ((void)(tag))
