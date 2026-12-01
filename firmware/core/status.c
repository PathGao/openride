#include "status.h"

openride_link_ColorScheme status_scheme_now(openride_link_ColorScheme setting, bool night)
{
    if (setting == openride_link_ColorScheme_COLOR_SCHEME_DAY || setting == openride_link_ColorScheme_COLOR_SCHEME_NIGHT) return setting;
    return night ? openride_link_ColorScheme_COLOR_SCHEME_NIGHT : openride_link_ColorScheme_COLOR_SCHEME_DAY;
}

bool status_changed(status_t *s, const openride_link_DeviceStatus *n)
{
    const openride_link_DeviceStatus *a = &s->sent;
    uint64_t df = a->storage_free_bytes > n->storage_free_bytes ? a->storage_free_bytes - n->storage_free_bytes
                                                                : n->storage_free_bytes - a->storage_free_bytes;
    bool same = s->have && a->battery_percent == n->battery_percent && a->charge == n->charge &&
                a->recording == n->recording && a->storage == n->storage && df < (1u << 20) &&
                a->storage_total_bytes == n->storage_total_bytes && a->gnss_fix == n->gnss_fix &&
                a->map_visible == n->map_visible && a->color_scheme_now == n->color_scheme_now;
    if (same) return false;                          /* battery_mv goes with the percent, not on its own */
    s->sent = *n;
    s->have = true;
    return true;
}
