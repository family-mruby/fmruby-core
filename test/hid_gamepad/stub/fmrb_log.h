#pragma once
// Quiet, with the arguments still checked against the format.
#include <stdio.h>
#define FMRB_LOG_QUIET(tag, ...) do { if (0) { printf(__VA_ARGS__); (void)(tag); } } while (0)
#define FMRB_LOGE FMRB_LOG_QUIET
#define FMRB_LOGW FMRB_LOG_QUIET
#define FMRB_LOGI FMRB_LOG_QUIET
#define FMRB_LOGD FMRB_LOG_QUIET
