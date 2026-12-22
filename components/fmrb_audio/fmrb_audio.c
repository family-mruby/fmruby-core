#include "fmrb_audio.h"
#include "fmrb_attr.h"

// The output settings (fmrb_audio.h). The kernel sets them from system_conf.
static struct {
    volatile bool muted;
    volatile uint8_t volume_step;
} audio_ctx = {
    .muted = false,
    .volume_step = FMRB_AUDIO_VOLUME_DEFAULT,
};

FMRB_EXT_RAM_BSS_ATTR static int16_t s_level_min_x10;
FMRB_EXT_RAM_BSS_ATTR static int16_t s_level_max_x10;

void fmrb_audio_set_muted(bool muted) {
    audio_ctx.muted = muted;
}

bool fmrb_audio_is_muted(void) {
    return audio_ctx.muted;
}

void fmrb_audio_set_volume_step(uint8_t step) {
    audio_ctx.volume_step = step > FMRB_AUDIO_VOLUME_MAX ? FMRB_AUDIO_VOLUME_MAX : step;
}

uint8_t fmrb_audio_volume_step(void) {
    return audio_ctx.volume_step;
}

void fmrb_audio_set_level_range(int16_t min_db_x10, int16_t max_db_x10) {
    if (min_db_x10 > max_db_x10) {
        int16_t t = min_db_x10;
        min_db_x10 = max_db_x10;
        max_db_x10 = t;
    }
    s_level_min_x10 = min_db_x10;
    s_level_max_x10 = max_db_x10;
}

void fmrb_audio_level_range(int16_t *min_db_x10, int16_t *max_db_x10) {
    if (min_db_x10) *min_db_x10 = s_level_min_x10;
    if (max_db_x10) *max_db_x10 = s_level_max_x10;
}

int16_t fmrb_audio_step_db_x10(uint8_t step, int16_t min_db_x10, int16_t max_db_x10) {
    if (step >= FMRB_AUDIO_VOLUME_MAX) return max_db_x10;
    int32_t span = (int32_t)max_db_x10 - min_db_x10;
    // Rounded to the nearest tenth of a dB.
    int32_t off = (span * step * 2 + FMRB_AUDIO_VOLUME_MAX) / (FMRB_AUDIO_VOLUME_MAX * 2);
    return (int16_t)(min_db_x10 + off);
}
