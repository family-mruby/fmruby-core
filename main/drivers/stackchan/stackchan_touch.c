// The head's touch sensor (stackchan_touch.h). The registers and their values
// are StackChan-BSP's (Si12T.cpp, touch_sensor.cpp; MIT, Copyright (c) 2026
// M5Stack Technology CO LTD).

#include "stackchan_touch.h"
#include "stackchan_events.h"

#include "display_local_task.h"
#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"

static const char *TAG = "stackchan";

#define SI12T_ADDR   0x68
#define SI12T_HZ     100000
#define REG_OUTPUT   0x10      // two bits a zone
#define RETRY_MS     2000

// s_lock guards s_seen and s_answers.
static fmrb_semaphore_t s_lock;
FMRB_EXT_RAM_BSS_ATTR static sc_events_t s_seen;
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_answers;
FMRB_EXT_RAM_BSS_ATTR static bool s_ready, s_said;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_retry_ms;

static bool begin(void)
{
    static const uint8_t regs[][2] = {
        { 0x0A, 0x00 }, { 0x0B, 0x00 }, { 0x0C, 0x00 }, { 0x0D, 0x00 }, { 0x0E, 0x00 }, { 0x0F, 0x00 },
        { 0x09, 0x0F }, { 0x09, 0x07 },
        { 0x08, 0x22 },                                                            // 10 s to recalibrate
        { 0x02, 0x33 }, { 0x03, 0x33 }, { 0x04, 0x33 }, { 0x05, 0x33 }, { 0x06, 0x33 },   // the sensitivity
    };
    for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
        if (display_local_i2c_write_reg8(SI12T_ADDR, regs[i][0], regs[i][1], SI12T_HZ) != FMRB_OK) return false;
    }
    return true;
}

static bool read_zones(uint8_t level[SC_ZONES])
{
    const uint8_t reg = REG_OUTPUT;
    uint8_t v;
    if (display_local_i2c_write(SI12T_ADDR, &reg, 1, SI12T_HZ) != FMRB_OK ||
        display_local_i2c_read(SI12T_ADDR, &v, 1, SI12T_HZ) != FMRB_OK) return false;
    // The sensor counts from the back of the head.
    for (int i = 0; i < SC_ZONES; i++) level[SC_ZONES - 1 - i] = (uint8_t)(v >> (i * 2) & 3);
    return true;
}

fmrb_err_t stackchan_touch_init(void)
{
    if (!s_lock) s_lock = fmrb_semaphore_create_mutex();
    return s_lock ? FMRB_OK : FMRB_ERR_NO_MEMORY;
}

bool stackchan_touch_look(uint8_t level[3])
{
    const uint64_t now = fmrb_hal_time_get_ms();
    if (!s_lock || (!s_ready && s_retry_ms && (int32_t)((uint32_t)now - s_retry_ms) < 0)) return false;
    if (!s_ready) s_ready = begin();
    const bool ok = s_ready = s_ready && read_zones(level);
    if (!ok) s_retry_ms = (uint32_t)now + RETRY_MS;
    if (!s_said || ok != s_answers) FMRB_LOGI(TAG, "touch: the sensor %s", ok ? "answers" : "does not answer");
    s_said = true;
    fmrb_semaphore_take(s_lock, FMRB_TICK_MAX);
    s_answers = ok;
    if (ok) sc_events_touch(&s_seen, now, level);
    fmrb_semaphore_give(s_lock);
    return ok;
}

size_t stackchan_touch_answer(char *out, size_t cap, const char **why)
{
    *why = "the touch sensor does not answer";
    if (!s_lock || !s_answers) return 0;
    fmrb_semaphore_take(s_lock, FMRB_TICK_MAX);
    const size_t n = sc_touch_json(&s_seen, fmrb_hal_time_get_ms(), out, cap);
    fmrb_semaphore_give(s_lock);
    return n;
}

size_t stackchan_touch_events(uint32_t since, char *out, size_t cap)
{
    if (s_lock) fmrb_semaphore_take(s_lock, FMRB_TICK_MAX);
    const size_t n = sc_events_json(&s_seen, fmrb_hal_time_get_ms(), since, out, cap);
    if (s_lock) fmrb_semaphore_give(s_lock);
    return n;
}
