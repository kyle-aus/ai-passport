// battery_level.c - turns raw fuel-gauge readings into a stable battery level.
// Pure C so tests/test_battery_level.c can run it on the host.
#include "battery.h"

void batt_filter_init(batt_filter_t *f)
{
    *f = (batt_filter_t){ .soc = -1, .level = BATT_UNKNOWN };
}

static int filtered(const batt_filter_t *f)
{
    const int *h = f->hist;
    if (f->n == 1) return h[0];
    if (f->n == 2) return h[0] < h[1] ? h[0] : h[1];      // the cautious one
    int lo = h[0] < h[1] ? h[0] : h[1];                    // median of three
    int hi = h[0] < h[1] ? h[1] : h[0];
    return h[2] < lo ? lo : h[2] > hi ? hi : h[2];
}

static batt_level_t on_battery_level(int soc, batt_level_t was)
{
    if (was == BATT_CRITICAL ? soc < BATT_CRIT_OFF : soc <= BATT_CRIT_ON) return BATT_CRITICAL;
    bool was_low = was == BATT_LOW || was == BATT_CRITICAL;
    if (was_low ? soc < BATT_LOW_OFF : soc <= BATT_LOW_ON) return BATT_LOW;
    return BATT_OK;
}

batt_level_t batt_filter_update(batt_filter_t *f, int soc_raw, bool usb)
{
    if (soc_raw < 0 || soc_raw > 100) {
        if (++f->fails >= BATT_MAX_FAILS) batt_filter_init(f);
        return f->level;
    }
    f->fails = 0;
    f->hist[f->next] = soc_raw;
    f->next = (f->next + 1) % 3;
    if (f->n < 3) f->n++;
    f->soc = filtered(f);

    if (usb) {
        bool full = f->level == BATT_FULL ? f->soc >= BATT_FULL_OFF : f->soc >= 100;
        f->level = full ? BATT_FULL : BATT_CHARGING;
    } else {
        f->level = on_battery_level(f->soc, f->level);
    }
    return f->level;
}
