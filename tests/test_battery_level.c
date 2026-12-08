// Host tests for Dino Hop's battery level logic (main/battery_level.c).
#include <stdbool.h>
#include <stdio.h>

#include "battery.h"

static int failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,      \
                    __LINE__, #cond);                                   \
            failures++;                                                 \
        }                                                               \
    } while (0)

static batt_level_t feed(batt_filter_t *f, int soc, bool usb, int times)
{
    batt_level_t level = BATT_UNKNOWN;
    for (int i = 0; i < times; i++) level = batt_filter_update(f, soc, usb);
    return level;
}

static void test_unknown_until_first_reading(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    CHECK(f.soc == -1);
    CHECK(batt_filter_update(&f, -1, false) == BATT_UNKNOWN);
    CHECK(batt_filter_update(&f, 101, false) == BATT_UNKNOWN);   // gauge not ready
    CHECK(batt_filter_update(&f, 60, false) == BATT_OK);
    CHECK(f.soc == 60);
}

static void test_single_spike_is_ignored(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    feed(&f, 60, false, 3);
    CHECK(batt_filter_update(&f, 3, false) == BATT_OK);           // one bad reading
    CHECK(f.soc == 60);
    CHECK(batt_filter_update(&f, 59, false) == BATT_OK);
    CHECK(f.soc == 59);
}

static void test_low_and_critical_with_hysteresis(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    CHECK(feed(&f, 16, false, 3) == BATT_OK);
    CHECK(feed(&f, 15, false, 3) == BATT_LOW);
    CHECK(feed(&f, 17, false, 3) == BATT_LOW);                    // no flicker back to OK
    CHECK(feed(&f, 18, false, 3) == BATT_OK);
    CHECK(feed(&f, 6, false, 3) == BATT_LOW);
    CHECK(feed(&f, 5, false, 3) == BATT_CRITICAL);
    CHECK(feed(&f, 7, false, 3) == BATT_CRITICAL);
    CHECK(feed(&f, 8, false, 3) == BATT_LOW);                     // recovering: LOW, not OK
    CHECK(feed(&f, 18, false, 3) == BATT_OK);
}

static void test_charging_and_full(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    CHECK(feed(&f, 10, false, 3) == BATT_LOW);
    CHECK(feed(&f, 10, true, 1) == BATT_CHARGING);                // plugged in: no low alert
    CHECK(feed(&f, 99, true, 3) == BATT_CHARGING);
    CHECK(feed(&f, 100, true, 3) == BATT_FULL);
    CHECK(feed(&f, 98, true, 3) == BATT_FULL);                    // holds while topped off
    CHECK(feed(&f, 96, true, 3) == BATT_CHARGING);
    CHECK(feed(&f, 100, true, 3) == BATT_FULL);
    CHECK(feed(&f, 100, false, 1) == BATT_OK);                    // unplugged
}

static void test_unplug_while_low_alerts_again(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    CHECK(feed(&f, 12, true, 3) == BATT_CHARGING);
    CHECK(feed(&f, 12, false, 1) == BATT_LOW);
}

static void test_lost_gauge_becomes_unknown(void)
{
    batt_filter_t f;
    batt_filter_init(&f);
    feed(&f, 50, false, 3);
    CHECK(feed(&f, -1, false, BATT_MAX_FAILS - 1) == BATT_OK);    // brief glitch keeps the level
    CHECK(f.soc == 50);
    CHECK(batt_filter_update(&f, -1, false) == BATT_UNKNOWN);
    CHECK(f.soc == -1);
    CHECK(batt_filter_update(&f, 40, false) == BATT_OK);           // and recovers
}

int main(void)
{
    test_unknown_until_first_reading();
    test_single_spike_is_ignored();
    test_low_and_critical_with_hysteresis();
    test_charging_and_full();
    test_unplug_while_low_alerts_again();
    test_lost_gauge_becomes_unknown();
    if (failures) {
        fprintf(stderr, "battery level tests: %d failure(s)\n", failures);
        return 1;
    }
    printf("battery level smoothing/threshold/charge tests: PASS\n");
    return 0;
}
