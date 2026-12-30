/*
 * audio_backend_none.c - no sound on the edge target (doc/cloudflare/plan.md
 * 5). init() fails, and boot.c then goes on without the APU task, which would
 * otherwise render silence around the clock.
 */

#include <stdbool.h>
#include <stdint.h>

#include "audio_backend.h"
#include "fmrb_err.h"

static fmrb_err_t none_init(void)
{
    return FMRB_ERR_NOT_SUPPORTED;
}

static bool none_ready(void)
{
    return false;
}

static void none_write(const int16_t *samples, int len, int channels)
{
    (void)samples;
    (void)len;
    (void)channels;
}

static const audio_backend_t s_backend_none = {
    .name  = "none",
    .init  = none_init,
    .ready = none_ready,
    .write = none_write,
};

const audio_backend_t *audio_backend(void)
{
    return &s_backend_none;
}
