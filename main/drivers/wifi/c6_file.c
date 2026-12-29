#include "c6_file.h"

#include <string.h>

const char *c6_file_path(int i)
{
    static const char *const places[] = {
        C6_FILE_STORAGE, "/mnt/sd/c6/" C6_FILE_NAME, "/tmp/" C6_FILE_NAME };
    return i >= 0 && i < (int)(sizeof(places) / sizeof(places[0])) ? places[i] : NULL;
}

bool c6_file_wanted(c6_state_t state)
{
    switch (state) {
    case C6_STATE_OK:
    case C6_STATE_OLD:
    case C6_STATE_NEW:
    case C6_STATE_SILENT:
    case C6_STATE_SUSPECT:
        return true;
    default:
        return false;
    }
}

int c6_file_find(c6_file_look_t look, void *arg, c6_image_t *img)
{
    for (int i = 0; c6_file_path(i); i++) {
        if (look(c6_file_path(i), img, arg) == C6_IMAGE_OK) return i;
    }
    memset(img, 0, sizeof(*img));
    return -1;
}

c6_file_fate_t c6_file_fate(c6_state_t state, const char *running, const char *sent,
                            bool wifi_connected)
{
    if (state != C6_STATE_OK) return C6_FILE_KEEP;
    if (sent[0] == '\0') return C6_FILE_REMOVE;
    uint32_t now[3], want[3];
    if (!c6_image_version(running, now) || !c6_image_version(sent, want) ||
        memcmp(now, want, sizeof(now)) != 0) {
        return C6_FILE_KEEP;
    }
    return wifi_connected ? C6_FILE_REMOVE : C6_FILE_LATER;
}
