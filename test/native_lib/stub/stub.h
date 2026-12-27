// Stand-ins for the firmware's headers, for the host test of fmrb_nlib_loader.c
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define FMRB_EXT_RAM_BSS_ATTR
#define FMRB_MAX_APPS 9
#define FMRB_LOGI(tag, ...) ((void)(tag), (void)snprintf(NULL, 0, __VA_ARGS__))

typedef int fmrb_err_t;
#define FMRB_OK 0
#define FMRB_O_RDONLY 1
typedef FILE *fmrb_file_t;

static inline fmrb_err_t fmrb_hal_file_open(const char *path, uint32_t flags, fmrb_file_t *f)
{
    (void)flags;
    *f = fopen(path, "rb");
    return *f ? FMRB_OK : -1;
}
static inline fmrb_err_t fmrb_hal_file_close(fmrb_file_t f) { return fclose(f); }
static inline fmrb_err_t fmrb_hal_file_size(fmrb_file_t f, uint32_t *size)
{
    fseek(f, 0, SEEK_END);
    *size = (uint32_t)ftell(f);
    rewind(f);
    return FMRB_OK;
}
// Slow, so that two loads of one library meet
extern int g_read_ms;
extern _Thread_local int t_killed_at;
static inline void fmrb_task_delay(int ms)
{
    const struct timespec t = { 0, ms * 1000000L };
    nanosleep(&t, NULL);
}
static inline fmrb_err_t fmrb_hal_file_read(fmrb_file_t f, void *p, size_t n, size_t *got)
{
    if (g_read_ms) fmrb_task_delay(g_read_ms);
    // A task that is deleted while it reads: this one never comes back
    if (t_killed_at && --t_killed_at == 0) for (;;) pause();
    *got = fread(p, 1, n, f);
    return FMRB_OK;
}
