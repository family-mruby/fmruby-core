/*
 * native_winops.c - see native_winops.h.
 */

#include "native_winops.h"

#include "fmrb_kernel.h"
#include "native_frame.h"

#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_LGUI 0xE3
#define HID_RGUI 0xE7

static struct {
    bool enabled;
    uint8_t gui_held;           /* bit 0 left Super, bit 1 right */
    uint8_t arrows_taken;       /* the arrows whose press was taken (bit per arrow) */
} s_wo;

void native_winops_setup(bool enabled)
{
    s_wo.enabled = enabled;
}

bool native_winops_enabled(void)
{
    return s_wo.enabled;
}

/* The app table exists once a frame has been shown (the input sources start
 * before it does). */
static bool ready(void)
{
    return s_wo.enabled && native_frame_seq() != 0;
}

bool native_winops_apply(int pid, fmrb_layout_op_t op, const char *why)
{
    return ready() && fmrb_app_layout_apply(pid, op, why);
}

bool native_winops_front(fmrb_layout_op_t op, const char *why)
{
    if (!ready()) return false;
    fmrb_hid_routing_t routing = { .target_pid = 0xFF };
    if (fmrb_kernel_get_hid_routing(&routing) != FMRB_OK || !routing.routing_enabled || routing.target_pid == 0xFF) {
        return false;
    }
    return native_winops_apply(routing.target_pid, op, why);
}

fmrb_layout_op_t native_winops_arrow(uint8_t usage)
{
    switch (usage) {
    case HID_LEFT: return FMRB_LAYOUT_DO_LEFT;
    case HID_RIGHT: return FMRB_LAYOUT_DO_RIGHT;
    case HID_UP: return FMRB_LAYOUT_DO_MAX;
    case HID_DOWN: return FMRB_LAYOUT_DO_RESTORE;
    default: return (fmrb_layout_op_t)0;
    }
}

bool native_winops_key(uint8_t usage, bool down)
{
    if (!s_wo.enabled) return false;
    if (usage == HID_LGUI || usage == HID_RGUI) {
        uint8_t bit = usage == HID_LGUI ? 1 : 2;
        if (down) s_wo.gui_held |= bit;
        else s_wo.gui_held &= (uint8_t)~bit;
        return false;
    }
    fmrb_layout_op_t op = native_winops_arrow(usage);
    if (op == 0) return false;
    uint8_t abit = (uint8_t)(1u << (usage - HID_RIGHT));
    if (!down) {
        if (!(s_wo.arrows_taken & abit)) return false;
        s_wo.arrows_taken &= (uint8_t)~abit;
        return true;
    }
    if (s_wo.gui_held == 0) return false;
    s_wo.arrows_taken |= abit;
    native_winops_front(op, "Super and an arrow");
    return true;
}
