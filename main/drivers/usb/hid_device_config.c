#include <string.h>
#include "esp_attr.h"
#include "hid_device_config.h"
#include "fmrb_toml.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_rtos.h"

static const char *TAG = "hid_config";

typedef struct {
    uint16_t vid;
    uint16_t pid;
    char name[32];
    bool skip_control_transfer;
    bool report_protocol;   // protocol = "report": ask the device for its own
                            // report format instead of the 3-byte Boot one
    hid_mouse_report_layout_t layout;
    uint8_t copy_len;  // report_len + 1 if has_report_id
} hid_mouse_config_entry_t;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    hid_gamepad_map_t map;
} hid_gamepad_map_entry_t;

typedef struct {
    hid_mouse_config_entry_t mice[HID_DEVICE_CONFIG_MAX_ENTRIES];
    int mouse_count;
    hid_gamepad_report_layout_t gamepads[HID_DEVICE_CONFIG_MAX_ENTRIES];
    int gamepad_count;
    hid_gamepad_map_entry_t gamepad_maps[HID_DEVICE_CONFIG_MAX_ENTRIES];
    int gamepad_map_count;
} hid_config_tables_t;

// PSRAM, the lock's block included. The lock is held for a lookup, and by a
// reload for as long as it takes to copy the tables it has read.
EXT_RAM_BSS_ATTR static hid_config_tables_t g_tables;
EXT_RAM_BSS_ATTR static fmrb_semaphore_t g_tables_lock;
EXT_RAM_BSS_ATTR static fmrb_static_semaphore_t g_tables_lock_block;

static void lock_tables(void)
{
    if (g_tables_lock) fmrb_semaphore_take(g_tables_lock, FMRB_MAX_DELAY);
}

static void unlock_tables(void)
{
    if (g_tables_lock) fmrb_semaphore_give(g_tables_lock);
}

// The string fmrb_toml_get_string gives is the caller's to free.
static void copy_string(const toml_table_t *tab, const char *key, char *out, size_t size)
{
    const char *s = fmrb_toml_get_string(tab, key, NULL);
    out[0] = '\0';
    if (!s) return;
    strncpy(out, s, size - 1);
    out[size - 1] = '\0';
    fmrb_toml_xfree((void *)s);
}

static void parse_field(const toml_table_t *tab, const char *key, hid_field_info_t *field)
{
    const toml_table_t *ftab = toml_table_in(tab, key);
    if (!ftab) {
        field->found = false;
        return;
    }

    field->bit_offset = (uint16_t)fmrb_toml_get_int(ftab, "offset", 0);
    field->bit_size = (uint8_t)fmrb_toml_get_int(ftab, "size", 8);
    field->logical_min = (int32_t)fmrb_toml_get_int(ftab, "min", -127);
    field->logical_max = (int32_t)fmrb_toml_get_int(ftab, "max", 127);
    field->is_relative = fmrb_toml_get_bool(ftab, "relative", true);
    field->found = true;
}

static void parse_gamepad_axis(const toml_table_t *tab, const char *key, hid_gamepad_axis_info_t *axis)
{
    const toml_table_t *ftab = toml_table_in(tab, key);
    if (!ftab) {
        axis->found = false;
        return;
    }
    axis->bit_offset = (uint16_t)fmrb_toml_get_int(ftab, "offset", 0);
    axis->bit_size = (uint8_t)fmrb_toml_get_int(ftab, "size", 8);
    axis->center = (int16_t)fmrb_toml_get_int(ftab, "center", 128);
    axis->found = true;
}

static void load_gamepad_entries(const toml_table_t *root, hid_config_tables_t *t)
{
    toml_array_t *gp_arr = toml_array_in(root, "gamepad");
    if (!gp_arr) return;

    int n = toml_array_nelem(gp_arr);
    FMRB_LOGI(TAG, "Loading %d gamepad device config(s) from %s", n, HID_DEVICE_CONFIG_PATH);

    static const char *axis_names[] = {"left_x", "left_y", "right_x", "right_y", "l2", "r2"};

    for (int i = 0; i < n && t->gamepad_count < HID_DEVICE_CONFIG_MAX_ENTRIES; i++) {
        const toml_table_t *entry = toml_table_at(gp_arr, i);
        if (!entry) continue;

        hid_gamepad_report_layout_t *e = &t->gamepads[t->gamepad_count];
        memset(e, 0, sizeof(*e));

        e->vid = (uint16_t)fmrb_toml_get_int(entry, "vid", 0);
        e->pid = (uint16_t)fmrb_toml_get_int(entry, "pid", 0);
        if (e->vid == 0 && e->pid == 0) {
            FMRB_LOGW(TAG, "Skipping gamepad entry %d: no vid/pid", i);
            continue;
        }

        copy_string(entry, "name", e->name, sizeof(e->name));

        e->report_len = (uint8_t)fmrb_toml_get_int(entry, "report_len", 8);

        // Buttons field
        const toml_table_t *btn_tab = toml_table_in(entry, "buttons");
        if (btn_tab) {
            e->buttons_bit_offset = (uint16_t)fmrb_toml_get_int(btn_tab, "offset", 0);
            e->buttons_bit_size = (uint8_t)fmrb_toml_get_int(btn_tab, "size", 16);
        }

        // HAT switch field
        const toml_table_t *hat_tab = toml_table_in(entry, "hat");
        if (hat_tab) {
            e->has_hat = true;
            e->hat_bit_offset = (uint16_t)fmrb_toml_get_int(hat_tab, "offset", 0);
            e->hat_bit_size = (uint8_t)fmrb_toml_get_int(hat_tab, "size", 4);
        }

        // Axes
        for (int a = 0; a < GAMEPAD_MAX_AXES; a++) {
            parse_gamepad_axis(entry, axis_names[a], &e->axes[a]);
        }

        e->valid = true;

        FMRB_LOGI(TAG, "  [%d] VID=0x%04X PID=0x%04X \"%s\" len=%d buttons=%d-bit hat=%s",
                  t->gamepad_count, e->vid, e->pid, e->name,
                  e->report_len, e->buttons_bit_size,
                  e->has_hat ? "yes" : "no");

        t->gamepad_count++;
    }

    FMRB_LOGI(TAG, "Loaded %d gamepad device config(s)", t->gamepad_count);
}

static int read_numbers(const toml_table_t *entry, const char *key, int64_t *out, int max)
{
    const toml_array_t *arr = toml_array_in(entry, key);
    int n = arr ? toml_array_nelem(arr) : 0;
    if (n > max) n = max;
    for (int i = 0; i < n; i++) {
        toml_datum_t d = toml_int_at(arr, i);
        out[i] = d.ok ? d.u.i : INT64_MIN;  // out of range: left as it is
    }
    return n;
}

static void load_gamepad_maps(const toml_table_t *root, hid_config_tables_t *t)
{
    const toml_array_t *arr = toml_array_in(root, "gamepad_map");
    int n = arr ? toml_array_nelem(arr) : 0;
    for (int i = 0; i < n && t->gamepad_map_count < HID_DEVICE_CONFIG_MAX_ENTRIES; i++) {
        const toml_table_t *entry = toml_table_at(arr, i);
        if (!entry) continue;

        hid_gamepad_map_entry_t *e = &t->gamepad_maps[t->gamepad_map_count];
        e->vid = (uint16_t)fmrb_toml_get_int(entry, "vid", 0);
        e->pid = (uint16_t)fmrb_toml_get_int(entry, "pid", 0);
        if (e->vid == 0 && e->pid == 0) {
            FMRB_LOGW(TAG, "Skipping gamepad map %d: no vid/pid", i);
            continue;
        }
        int64_t buttons[GAMEPAD_MAX_BUTTONS];
        int64_t axes[GAMEPAD_MAX_AXES];
        int button_count = read_numbers(entry, "buttons", buttons, GAMEPAD_MAX_BUTTONS);
        int axis_count = read_numbers(entry, "axes", axes, GAMEPAD_MAX_AXES);
        hid_gamepad_map_set(&e->map, buttons, button_count, axes, axis_count);
        FMRB_LOGI(TAG, "Gamepad map for VID=0x%04X PID=0x%04X", e->vid, e->pid);
        t->gamepad_map_count++;
    }
}

static void load_mouse_entries(const toml_table_t *root, hid_config_tables_t *t)
{
    toml_array_t *mouse_arr = toml_array_in(root, "mouse");
    if (!mouse_arr) return;

    int n = toml_array_nelem(mouse_arr);
    FMRB_LOGI(TAG, "Loading %d mouse device config(s) from %s", n, HID_DEVICE_CONFIG_PATH);

    for (int i = 0; i < n && t->mouse_count < HID_DEVICE_CONFIG_MAX_ENTRIES; i++) {
        const toml_table_t *entry = toml_table_at(mouse_arr, i);
        if (!entry) continue;

        hid_mouse_config_entry_t *e = &t->mice[t->mouse_count];
        memset(e, 0, sizeof(*e));

        e->vid = (uint16_t)fmrb_toml_get_int(entry, "vid", 0);
        e->pid = (uint16_t)fmrb_toml_get_int(entry, "pid", 0);
        if (e->vid == 0 && e->pid == 0) {
            FMRB_LOGW(TAG, "Skipping entry %d: no vid/pid", i);
            continue;
        }

        copy_string(entry, "name", e->name, sizeof(e->name));

        e->skip_control_transfer = fmrb_toml_get_bool(entry, "skip_control_transfer", false);
        // A Boot Interface mouse answers with 3 bytes -- buttons, X, Y --
        // and its wheel is simply not in them. protocol = "report" asks
        // this one device for its native format instead. Only a device
        // named here is asked; every other mouse keeps the boot path.
        {
            char proto_s[8];
            copy_string(entry, "protocol", proto_s, sizeof(proto_s));
            e->report_protocol = (strcmp(proto_s, "report") == 0);
        }

        int64_t report_id = fmrb_toml_get_int(entry, "report_id", -1);
        int64_t report_len = fmrb_toml_get_int(entry, "report_len", 3);

        e->layout.valid = true;
        if (report_id >= 0) {
            e->layout.has_report_id = true;
            e->layout.report_id = (uint8_t)report_id;
        } else {
            e->layout.has_report_id = false;
            e->layout.report_id = 0;
        }
        e->layout.report_byte_len = (uint16_t)report_len;

        parse_field(entry, "buttons", &e->layout.buttons);
        parse_field(entry, "x", &e->layout.x);
        parse_field(entry, "y", &e->layout.y);
        // Naming the wheel here is what turns it on -- this file is the
        // whitelist. A device without a `wheel` table keeps the behaviour
        // it has always had.
        parse_field(entry, "wheel", &e->layout.wheel);
        e->layout.wheel_enabled = e->layout.wheel.found;

        e->copy_len = (uint8_t)(report_len + (e->layout.has_report_id ? 1 : 0));
        if (e->copy_len > 64) e->copy_len = 64;

        FMRB_LOGI(TAG, "  [%d] VID=0x%04X PID=0x%04X \"%s\" report_id=%s(%d) len=%d %s",
                  t->mouse_count, e->vid, e->pid, e->name,
                  e->layout.has_report_id ? "yes" : "no",
                  e->layout.report_id,
                  (int)report_len,
                  e->layout.x.is_relative ? "rel" : "abs");
        if (e->report_protocol) {
            FMRB_LOGI(TAG, "       report protocol requested");
        }
        if (e->layout.wheel_enabled) {
            FMRB_LOGI(TAG, "       wheel enabled: off=%u sz=%u",
                      e->layout.wheel.bit_offset, e->layout.wheel.bit_size);
        }

        t->mouse_count++;
    }

    FMRB_LOGI(TAG, "Loaded %d mouse device config(s)", t->mouse_count);
}

bool hid_device_config_reload(void)
{
    char errbuf[128];
    bool found = false;
    toml_table_t *root = fmrb_toml_load_file_found(HID_DEVICE_CONFIG_PATH, errbuf, sizeof(errbuf), &found);
    if (!root && found) {
        FMRB_LOGW(TAG, "%s not used: %s", HID_DEVICE_CONFIG_PATH, errbuf);
        return false;
    }

    hid_config_tables_t *t = fmrb_sys_malloc(sizeof(*t));
    if (!t) {
        FMRB_LOGE(TAG, "No memory to read %s", HID_DEVICE_CONFIG_PATH);
        toml_free(root);
        return false;
    }
    memset(t, 0, sizeof(*t));
    if (root) {
        load_mouse_entries(root, t);
        load_gamepad_entries(root, t);
        load_gamepad_maps(root, t);
        toml_free(root);
    } else {
        FMRB_LOGI(TAG, "No HID device config file (%s), using defaults", HID_DEVICE_CONFIG_PATH);
    }

    lock_tables();
    g_tables = *t;
    unlock_tables();
    fmrb_sys_free(t);
    return true;
}

void hid_device_config_init(void)
{
    if (!g_tables_lock) {
        g_tables_lock = fmrb_semaphore_create_mutex_static(&g_tables_lock_block);
    }
    hid_device_config_reload();
}

// The entry of a mouse, or NULL. With the lock held.
static const hid_mouse_config_entry_t *mouse_entry(uint16_t vid, uint16_t pid)
{
    for (int i = 0; i < g_tables.mouse_count; i++) {
        if (g_tables.mice[i].vid == vid && g_tables.mice[i].pid == pid) {
            return &g_tables.mice[i];
        }
    }
    return NULL;
}

bool hid_device_config_find_mouse(uint16_t vid, uint16_t pid,
                                   hid_mouse_report_layout_t *layout_out,
                                   uint8_t *copy_len_out)
{
    lock_tables();
    const hid_mouse_config_entry_t *e = mouse_entry(vid, pid);
    if (e) {
        *layout_out = e->layout;
        *copy_len_out = e->copy_len;
        FMRB_LOGI(TAG, "Config match: VID=0x%04X PID=0x%04X \"%s\"", vid, pid, e->name);
    }
    unlock_tables();
    return e != NULL;
}

bool hid_device_config_find_gamepad(uint16_t vid, uint16_t pid,
                                     hid_gamepad_report_layout_t *layout_out)
{
    bool found = false;
    lock_tables();
    for (int i = 0; i < g_tables.gamepad_count && !found; i++) {
        const hid_gamepad_report_layout_t *e = &g_tables.gamepads[i];
        if (e->vid == vid && e->pid == pid) {
            *layout_out = *e;
            FMRB_LOGI(TAG, "Gamepad config match: VID=0x%04X PID=0x%04X \"%s\"", vid, pid, e->name);
            found = true;
        }
    }
    unlock_tables();
    return found;
}

bool hid_device_config_find_gamepad_map(uint16_t vid, uint16_t pid, hid_gamepad_map_t *map_out)
{
    memset(map_out, 0, sizeof(*map_out));
    lock_tables();
    for (int i = 0; i < g_tables.gamepad_map_count && !map_out->valid; i++) {
        const hid_gamepad_map_entry_t *e = &g_tables.gamepad_maps[i];
        if (e->vid == vid && e->pid == pid) *map_out = e->map;
    }
    unlock_tables();
    return map_out->valid;
}

bool hid_device_config_wants_report_protocol(uint16_t vid, uint16_t pid)
{
    lock_tables();
    const hid_mouse_config_entry_t *e = mouse_entry(vid, pid);
    bool wants = e && e->report_protocol;
    unlock_tables();
    return wants;
}

bool hid_device_config_skip_control_transfer(uint16_t vid, uint16_t pid)
{
    lock_tables();
    const hid_mouse_config_entry_t *e = mouse_entry(vid, pid);
    bool skip = e && e->skip_control_transfer;
    unlock_tables();
    return skip;
}
