// hid_gamepad.c - see hid_gamepad.h

#include <string.h>
#include "hid_gamepad.h"

// ---- the report descriptor ----

// Item prefixes without the size bits (HID 1.11, 6.2.2)
#define ITEM_INPUT          0x80
#define ITEM_OUTPUT         0x90
#define ITEM_COLLECTION     0xA0
#define ITEM_FEATURE        0xB0
#define ITEM_END_COLLECTION 0xC0
#define ITEM_USAGE_PAGE     0x04
#define ITEM_LOGICAL_MIN    0x14
#define ITEM_LOGICAL_MAX    0x24
#define ITEM_REPORT_SIZE    0x74
#define ITEM_REPORT_ID      0x84
#define ITEM_REPORT_COUNT   0x94
#define ITEM_PUSH           0xA4
#define ITEM_POP            0xB4
#define ITEM_USAGE          0x08
#define ITEM_USAGE_MIN      0x18
#define ITEM_USAGE_MAX      0x28
#define ITEM_LONG           0xFE

#define PAGE_DESKTOP 0x01
#define PAGE_BUTTON  0x09

#define USAGE_JOYSTICK 0x04
#define USAGE_GAMEPAD  0x05
#define USAGE_X        0x30     // X, Y, Z, Rx, Ry, Rz follow each other
#define USAGE_RZ       0x35
#define USAGE_HAT      0x39

#define COLLECTION_APPLICATION 0x01

#define INPUT_CONSTANT 0x01
#define INPUT_VARIABLE 0x02
#define INPUT_RELATIVE 0x04

#define MAX_USAGES 16
#define MAX_PUSH   4

// Bits 12 to 15 are the d-pad when there is a hat.
#define BUTTONS_BESIDE_HAT 12

enum { AXIS_X, AXIS_Y, AXIS_Z, AXIS_RX, AXIS_RY, AXIS_RZ, AXIS_KINDS };

typedef struct {
    uint16_t usage_page;
    int32_t logical_min;
    int32_t logical_max;
    uint32_t logical_max_u;     // the same bytes read without a sign
    uint32_t report_size;
    uint32_t report_count;
    uint8_t report_id;
} globals_t;

typedef struct {
    globals_t g;
    globals_t pushed[MAX_PUSH];
    int pushed_count;
    uint32_t usages[MAX_USAGES];
    int usage_count;
    uint32_t usage_min;
    uint32_t usage_max;
    bool has_id;                // Report IDs are in use
    uint16_t bits[256];         // input bits so far, by Report ID
    int depth;
    int pad_depth;              // depth of the pad's collection, -1 outside
    // The pad found so far, all in the report of one ID.
    uint8_t id;
    hid_gamepad_report_layout_t *out;
    hid_gamepad_axis_info_t axes[AXIS_KINDS];
    uint32_t end_bit;           // end of the last field in use
} parser_t;

static uint32_t item_unsigned(const uint8_t *d, int size)
{
    uint32_t v = 0;
    for (int i = 0; i < size; i++) v |= (uint32_t)d[i] << (8 * i);
    return v;
}

static int32_t item_signed(const uint8_t *d, int size)
{
    uint32_t v = item_unsigned(d, size);
    if (size == 1) return (int8_t)v;
    if (size == 2) return (int16_t)v;
    return (int32_t)v;
}

static bool complete(const parser_t *p)
{
    return p->axes[AXIS_X].found && p->axes[AXIS_Y].found && p->out->buttons_bit_size > 0;
}

static void start_over(parser_t *p)
{
    memset(p->out, 0, sizeof(*p->out));
    memset(p->axes, 0, sizeof(p->axes));
    p->id = p->g.report_id;
    p->end_bit = 0;
}

static void clear_locals(parser_t *p)
{
    p->usage_count = 0;
    p->usage_min = 0;
    p->usage_max = 0;
}

// Usage of the i-th field of an item. The last one listed goes on for the rest.
static uint32_t usage_of(const parser_t *p, uint32_t i)
{
    if (p->usage_count > 0) {
        return p->usages[i < (uint32_t)p->usage_count ? i : (uint32_t)p->usage_count - 1];
    }
    uint32_t u = p->usage_min + i;
    return u <= p->usage_max ? u : 0;
}

static void use_until(parser_t *p, uint32_t bit)
{
    if (bit > p->end_bit) p->end_bit = bit;
}

static void add_buttons(parser_t *p, uint32_t at, uint32_t room)
{
    hid_gamepad_report_layout_t *l = p->out;
    uint32_t n = p->g.report_count;
    if (p->g.report_size != 1 || at >= room) return;
    if (n > room - at) n = room - at;
    if (l->buttons_bit_size == 0) {
        l->buttons_bit_offset = (uint16_t)at;
    } else if (at != (uint32_t)l->buttons_bit_offset + l->buttons_bit_size) {
        return;
    }
    if (n > (uint32_t)(GAMEPAD_MAX_BUTTONS - l->buttons_bit_size)) {
        n = GAMEPAD_MAX_BUTTONS - l->buttons_bit_size;
    }
    l->buttons_bit_size = (uint8_t)(l->buttons_bit_size + n);
}

static void add_field(parser_t *p, uint32_t usage, uint32_t at)
{
    const globals_t *g = &p->g;
    // 0..65535 in two bytes reads as 0..-1 with a sign.
    int32_t max = (g->logical_min >= 0 && g->logical_max < 0) ? (int32_t)g->logical_max_u
                                                               : g->logical_max;
    if (usage == USAGE_HAT && !p->out->has_hat && g->report_size <= 8 &&
        g->logical_min >= 0 && g->logical_min <= 8) {
        p->out->has_hat = true;
        p->out->hat_bit_offset = (uint16_t)at;
        p->out->hat_bit_size = (uint8_t)g->report_size;
        p->out->hat_min = (uint8_t)g->logical_min;
        p->out->hat_step = (max - g->logical_min == 3) ? 2 : 1;
        use_until(p, at + g->report_size);
    } else if (usage >= USAGE_X && usage <= USAGE_RZ && g->report_size >= 2 &&
               g->report_size <= 32 && max > g->logical_min) {
        hid_gamepad_axis_info_t *a = &p->axes[usage - USAGE_X];
        if (a->found) return;
        a->bit_offset = (uint16_t)at;
        a->bit_size = (uint8_t)g->report_size;
        a->scaled = true;
        a->logical_min = g->logical_min;
        a->logical_max = max;
        a->found = true;
        use_until(p, at + g->report_size);
    }
}

static void input_item(parser_t *p, uint32_t flags)
{
    const globals_t *g = &p->g;
    uint32_t at = p->bits[g->report_id];
    // Nothing past the bytes that arrive can be read.
    uint32_t room = (GAMEPAD_MAX_REPORT_LEN - (p->has_id ? 1 : 0)) * 8;
    if (p->pad_depth >= 0 && g->report_id == p->id &&
        (flags & (INPUT_CONSTANT | INPUT_VARIABLE | INPUT_RELATIVE)) == INPUT_VARIABLE) {
        if (g->usage_page == PAGE_BUTTON) {
            add_buttons(p, at, room);
        } else if (g->usage_page == PAGE_DESKTOP && g->report_size > 0) {
            for (uint32_t i = 0; i < g->report_count; i++) {
                uint32_t bit = at + i * g->report_size;
                if (bit >= room || g->report_size > room - bit) break;
                add_field(p, usage_of(p, i), bit);
            }
        }
    }
    // A broken descriptor must not wrap this round.
    uint64_t next = (uint64_t)at + (uint64_t)g->report_size * g->report_count;
    p->bits[g->report_id] = next > 0xFFFF ? 0xFFFF : (uint16_t)next;
}

static bool pad_usage(const parser_t *p)
{
    if (p->g.usage_page != PAGE_DESKTOP) return false;
    for (int i = 0; i < p->usage_count; i++) {
        if (p->usages[i] == USAGE_JOYSTICK || p->usages[i] == USAGE_GAMEPAD) return true;
    }
    return false;
}

static bool finish(parser_t *p)
{
    hid_gamepad_report_layout_t *l = p->out;
    if (!complete(p)) {
        memset(l, 0, sizeof(*l));
        return false;
    }
    bool right_is_r = p->axes[AXIS_RX].found || p->axes[AXIS_RY].found;
    l->axes[GAMEPAD_AXIS_LEFT_X] = p->axes[AXIS_X];
    l->axes[GAMEPAD_AXIS_LEFT_Y] = p->axes[AXIS_Y];
    l->axes[GAMEPAD_AXIS_RIGHT_X] = p->axes[right_is_r ? AXIS_RX : AXIS_Z];
    l->axes[GAMEPAD_AXIS_RIGHT_Y] = p->axes[right_is_r ? AXIS_RY : AXIS_RZ];
    if (right_is_r) {
        l->axes[GAMEPAD_AXIS_L2] = p->axes[AXIS_Z];
        l->axes[GAMEPAD_AXIS_R2] = p->axes[AXIS_RZ];
    }
    if (l->has_hat && l->buttons_bit_size > BUTTONS_BESIDE_HAT) {
        l->buttons_bit_size = BUTTONS_BESIDE_HAT;
    }
    use_until(p, (uint32_t)l->buttons_bit_offset + l->buttons_bit_size);
    l->has_report_id = p->has_id;
    l->report_id = p->id;
    l->report_len = (uint8_t)((p->end_bit + 7) / 8 + (p->has_id ? 1 : 0));
    l->valid = true;
    return true;
}

bool hid_gamepad_parse(const uint8_t *desc, size_t desc_len, hid_gamepad_report_layout_t *out)
{
    if (out == NULL) return false;
    memset(out, 0, sizeof(*out));
    if (desc == NULL) return false;

    parser_t p;
    memset(&p, 0, sizeof(p));
    p.out = out;
    p.pad_depth = -1;

    size_t pos = 0;
    while (pos < desc_len) {
        uint8_t prefix = desc[pos];
        if (prefix == ITEM_LONG) {
            if (pos + 2 >= desc_len) break;
            pos += 3 + (size_t)desc[pos + 1];
            continue;
        }
        int size = (prefix & 3) == 3 ? 4 : (prefix & 3);
        if (pos + 1 + (size_t)size > desc_len) break;
        const uint8_t *d = &desc[pos + 1];
        uint32_t v = item_unsigned(d, size);
        pos += 1 + (size_t)size;

        switch (prefix & 0xFC) {
        case ITEM_USAGE_PAGE:   p.g.usage_page = (uint16_t)v; break;
        case ITEM_LOGICAL_MIN:  p.g.logical_min = item_signed(d, size); break;
        case ITEM_LOGICAL_MAX:
            p.g.logical_max = item_signed(d, size);
            p.g.logical_max_u = v;
            break;
        case ITEM_REPORT_SIZE:  p.g.report_size = v; break;
        case ITEM_REPORT_COUNT: p.g.report_count = v; break;
        case ITEM_REPORT_ID:
            p.g.report_id = (uint8_t)v;
            p.has_id = true;
            if (p.pad_depth >= 0 && p.g.report_id != p.id) {
                if (complete(&p)) return finish(&p);
                start_over(&p);
            }
            break;
        case ITEM_PUSH:
            if (p.pushed_count < MAX_PUSH) p.pushed[p.pushed_count++] = p.g;
            break;
        case ITEM_POP:
            if (p.pushed_count > 0) p.g = p.pushed[--p.pushed_count];
            break;
        case ITEM_USAGE:
            if (p.usage_count < MAX_USAGES) p.usages[p.usage_count++] = v;
            break;
        case ITEM_USAGE_MIN:    p.usage_min = v; break;
        case ITEM_USAGE_MAX:    p.usage_max = v; break;
        case ITEM_COLLECTION:
            if (p.pad_depth < 0 && v == COLLECTION_APPLICATION && pad_usage(&p)) {
                p.pad_depth = p.depth;
                start_over(&p);
            }
            p.depth++;
            clear_locals(&p);
            break;
        case ITEM_END_COLLECTION:
            p.depth--;
            if (p.pad_depth >= 0 && p.depth <= p.pad_depth) {
                if (complete(&p)) return finish(&p);
                p.pad_depth = -1;
            }
            clear_locals(&p);
            break;
        case ITEM_INPUT:
            input_item(&p, v);
            clear_locals(&p);
            break;
        case ITEM_OUTPUT:
        case ITEM_FEATURE:
            clear_locals(&p);
            break;
        default:
            break;
        }
    }
    // Cut short inside the pad's collection: what was described counts.
    if (p.pad_depth < 0) start_over(&p);
    return finish(&p);
}

// ---- one report ----

bool hid_gamepad_is_builtin(uint16_t vid, uint16_t pid)
{
    if (vid == VID_SONY) return pid == PID_PS5_DUALSENSE;
    if (vid == VID_LOGITECH) return pid == PID_LOGITECH_F310 || pid == PID_LOGITECH_F710;
    return false;
}

// Extract unsigned bits from report data at arbitrary bit offset
static uint32_t extract_bits(const uint8_t *data, size_t data_len, uint16_t bit_offset, uint8_t bit_size)
{
    if (bit_size == 0 || bit_size > 32) return 0;
    uint32_t result = 0;
    for (int i = 0; i < bit_size; i++) {
        uint32_t bit_pos = (uint32_t)bit_offset + i;
        uint32_t byte_idx = bit_pos / 8;
        if (byte_idx >= data_len) break;
        if (data[byte_idx] & (1 << (bit_pos % 8))) {
            result |= (1U << i);
        }
    }
    return result;
}

// Any width and sign, to -128..127 with the middle of the range at 0.
static int16_t scale_axis(const hid_gamepad_axis_info_t *axis, uint32_t raw)
{
    int64_t v = raw;
    if (axis->logical_min < 0 && (raw & (1U << (axis->bit_size - 1)))) {
        v -= (int64_t)1 << axis->bit_size;
    }
    int64_t min = axis->logical_min;
    int64_t range = (int64_t)axis->logical_max - min;
    if (v < min) v = min;
    if (v > axis->logical_max) v = axis->logical_max;
    return (int16_t)(((v - min) * 255 + range / 2) / range - 128);
}

// HAT switch -> D-pad buttons (bits 12-15: up, down, left, right)
static uint16_t hat_buttons(const hid_gamepad_report_layout_t *layout, const uint8_t *data, size_t len)
{
    // HAT values: 0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW
    static const uint16_t hat_map[8] = {
        0x1000,          // 0: up
        0x1000 | 0x8000, // 1: up+right
        0x8000,          // 2: right
        0x2000 | 0x8000, // 3: down+right
        0x2000,          // 4: down
        0x2000 | 0x4000, // 5: down+left
        0x4000,          // 6: left
        0x1000 | 0x4000, // 7: up+left
    };
    uint8_t hat = (uint8_t)extract_bits(data, len, layout->hat_bit_offset, layout->hat_bit_size);
    if (hat < layout->hat_min) return 0;
    uint32_t dir = (uint32_t)(hat - layout->hat_min) * (layout->hat_step ? layout->hat_step : 1);
    return dir <= 7 ? hat_map[dir] : 0;
}

bool hid_gamepad_read(const hid_gamepad_report_layout_t *layout, uint16_t vid, uint16_t pid,
                      const uint8_t *data, size_t len, hid_gamepad_state_t *out)
{
    memset(out, 0, sizeof(*out));

    if (layout->valid) {
        if (len < layout->report_len) return false;
        if (layout->has_report_id) {
            if (len < 1 || data[0] != layout->report_id) return false;
            data++;
            len--;
        }
        if (layout->buttons_bit_size > 0) {
            out->buttons = (uint16_t)extract_bits(data, len, layout->buttons_bit_offset,
                                                  layout->buttons_bit_size);
        }
        for (int a = 0; a < GAMEPAD_MAX_AXES; a++) {
            const hid_gamepad_axis_info_t *axis = &layout->axes[a];
            if (!axis->found) continue;
            uint32_t raw = extract_bits(data, len, axis->bit_offset, axis->bit_size);
            out->axes[a] = axis->scaled ? scale_axis(axis, raw)
                                        : (int16_t)((int32_t)raw - axis->center);
        }
        if (layout->has_hat) {
            out->buttons |= hat_buttons(layout, data, len);
        }
        return true;
    }

    if (vid == VID_SONY && pid == PID_PS5_DUALSENSE) {
        // PS5 DualSense report format (64 bytes, USB mode)
        if (len < 10) return false;
        out->axes[GAMEPAD_AXIS_LEFT_X] = (int16_t)((int)data[1] - 128);
        out->axes[GAMEPAD_AXIS_LEFT_Y] = (int16_t)((int)data[2] - 128);
        out->axes[GAMEPAD_AXIS_RIGHT_X] = (int16_t)((int)data[3] - 128);
        out->axes[GAMEPAD_AXIS_RIGHT_Y] = (int16_t)((int)data[4] - 128);
        out->axes[GAMEPAD_AXIS_L2] = data[5];
        out->axes[GAMEPAD_AXIS_R2] = data[6];
        out->buttons = ((uint16_t)data[8]) | (((uint16_t)data[9]) << 8);
        return true;
    }

    if (vid == VID_LOGITECH) {
        // Logitech gamepad report format (8 bytes)
        if (len < 6) return false;
        out->axes[GAMEPAD_AXIS_LEFT_X] = (int8_t)data[0];
        out->axes[GAMEPAD_AXIS_LEFT_Y] = (int8_t)data[1];
        out->axes[GAMEPAD_AXIS_RIGHT_X] = (int8_t)data[2];
        out->axes[GAMEPAD_AXIS_RIGHT_Y] = (int8_t)data[3];
        out->buttons = ((uint16_t)data[4]) | (((uint16_t)data[5]) << 8);
        if (len >= 8) {
            out->axes[GAMEPAD_AXIS_L2] = data[6];
            out->axes[GAMEPAD_AXIS_R2] = data[7];
        }
        return true;
    }

    return false;  // Unknown format
}

// ---- the map ----

void hid_gamepad_map_set(hid_gamepad_map_t *map, const int64_t *buttons, int button_count,
                         const int64_t *axes, int axis_count)
{
    for (int n = 0; n < GAMEPAD_MAX_BUTTONS; n++) {
        bool ok = n < button_count && buttons[n] >= -1 &&
                  buttons[n] < GAMEPAD_MAX_BUTTONS + 2 * GAMEPAD_MAX_AXES;
        map->buttons[n] = (int8_t)(ok ? buttons[n] : n);
    }
    for (int n = 0; n < GAMEPAD_MAX_AXES; n++) {
        bool ok = n < axis_count && axes[n] >= -GAMEPAD_MAX_AXES && axes[n] < GAMEPAD_MAX_AXES;
        map->axes[n] = (int8_t)(ok ? axes[n] : n);
    }
    map->valid = true;
}

static bool map_pressed(const hid_gamepad_state_t *own, int source)
{
    if (source < 0) return false;
    if (source < GAMEPAD_MAX_BUTTONS) return (own->buttons >> source) & 1;
    int16_t v = own->axes[(source - GAMEPAD_MAX_BUTTONS) / 2];
    return (source & 1) ? v <= -GAMEPAD_AXIS_PRESSED : v >= GAMEPAD_AXIS_PRESSED;
}

static int16_t reversed(int16_t v)
{
    if (v == -128) return 127;  // the end of the usual range, not one past it
    if (v == INT16_MIN) return INT16_MAX;
    return (int16_t)-v;
}

void hid_gamepad_map_apply(const hid_gamepad_map_t *map, hid_gamepad_state_t *state)
{
    if (!map->valid) return;
    const hid_gamepad_state_t own = *state;
    state->buttons = 0;
    for (int n = 0; n < GAMEPAD_MAX_BUTTONS; n++) {
        if (map_pressed(&own, map->buttons[n])) state->buttons |= (uint16_t)(1U << n);
    }
    for (int n = 0; n < GAMEPAD_MAX_AXES; n++) {
        int from = map->axes[n];
        state->axes[n] = from >= 0 ? own.axes[from] : reversed(own.axes[-(from + 1)]);
    }
}
