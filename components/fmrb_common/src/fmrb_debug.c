#include "fmrb_debug.h"

static bool s_uart_stats = false;

bool fmrb_uart_stats_enabled(void)
{
    return s_uart_stats;
}

void fmrb_uart_stats_set(bool enabled)
{
    s_uart_stats = enabled;
}
