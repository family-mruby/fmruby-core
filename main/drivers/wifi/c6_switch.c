#include "c6_switch.h"
#include "c6_image.h"

#define NO_ANSWER     (-1)      /* ESP_FAIL */
#define NOT_SUPPORTED 0x106     /* ESP_ERR_NOT_SUPPORTED */

c6_switch_t c6_switch_of(const char *running)
{
    uint32_t v[3];
    if (!c6_image_version(running, v) || v[0] == 0) return C6_SWITCH_UNKNOWN;
    return v[0] > 2 || (v[0] == 2 && v[1] >= 6) ? C6_SWITCH_WHEN_TOLD : C6_SWITCH_AT_END;
}

bool c6_switch_activates(c6_switch_t how)
{
    return how != C6_SWITCH_AT_END;
}

bool c6_switch_may_be_at_end(c6_switch_t how)
{
    return how != C6_SWITCH_WHEN_TOLD;
}

bool c6_switch_done(c6_switch_t how, int activate_rc)
{
    if (activate_rc == 0) return true;
    return how == C6_SWITCH_UNKNOWN &&
           (activate_rc == NO_ANSWER || activate_rc == NOT_SUPPORTED);
}
