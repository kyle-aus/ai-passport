// battery.h - battery level, charge state and alerts from the CW2017 fuel gauge.
//
// The Passport has no charge-status pin and the gauge reports only percent and
// voltage, so "charging" means a computer is connected over USB (its USB frames
// are visible to the ESP32-C3). A wall charger or power bank cannot be detected:
// the level then simply climbs, and low-battery alerts clear on their own.
#pragma once

#include <stdbool.h>

typedef enum {
    BATT_UNKNOWN,       // gauge not read yet or not answering: hide the indicator
    BATT_OK,
    BATT_LOW,           // <= BATT_LOW_ON %: please charge
    BATT_CRITICAL,      // <= BATT_CRIT_ON %: charge now
    BATT_CHARGING,      // computer connected, not full yet
    BATT_FULL,          // computer connected and 100 %
} batt_level_t;

typedef struct {
    int soc;            // 0..100 (smoothed), -1 = unknown
    int mv;             // cell voltage, -1 = unknown
    bool usb;           // a USB host (computer) is connected
    batt_level_t level;
} batt_state_t;

// Starts the background task that reads the gauge. Call once, after audio init
// (the gauge shares the codec's I2C bus, which audio init creates).
void batt_start(void);

// Latest state; cheap, safe to call every frame from any task.
batt_state_t batt_get(void);

// ---- level logic (no ESP-IDF dependencies; unit-tested on the host) ----
#define BATT_LOW_ON     15  // enter LOW at or below this percent ...
#define BATT_LOW_OFF    18  // ... and leave it at or above this one
#define BATT_CRIT_ON    5
#define BATT_CRIT_OFF   8
#define BATT_FULL_OFF   97  // FULL (entered at 100 %) holds down to this percent
#define BATT_MAX_FAILS  5   // consecutive failed reads before the level is UNKNOWN

typedef struct {
    int hist[3];        // recent raw readings, for a median
    int n, next;
    int fails;
    int soc;            // filtered percent, -1 = none yet
    batt_level_t level;
} batt_filter_t;

void batt_filter_init(batt_filter_t *f);

// Feed one reading (soc_raw < 0 = read failed). Returns the new level.
batt_level_t batt_filter_update(batt_filter_t *f, int soc_raw, bool usb);
