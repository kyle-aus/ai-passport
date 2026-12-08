// bootloader_start.c - second-stage bootloader for the Passport app menu.
//
// Same as ESP-IDF's stock bootloader except for one rule: a cold start (the
// power button, plugging in a flat battery, a brown-out) always boots the menu
// in the factory partition. Every other reset - the menu's esp_restart(), an
// app waking from its own deep sleep, a crash, esptool after flashing - boots
// the app the otadata partition points at, i.e. the one picked last.
//
// The power button cuts power in hardware and no app can see it, so this is
// the only place that can tell "turned on" apart from "woke up".
#include <stdbool.h>
#include <sys/reent.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"

static const char *TAG = "boot";

static bool cold_start(soc_reset_reason_t r)
{
    return r == RESET_REASON_CHIP_POWER_ON || r == RESET_REASON_SYS_BROWN_OUT ||
           r == RESET_REASON_CORE_PWR_GLITCH;
}

static int select_partition_number(bootloader_state_t *bs)
{
    if (!bootloader_utility_load_partition_table(bs)) {
        ESP_LOGE(TAG, "load partition table error!");
        return INVALID_INDEX;
    }
    soc_reset_reason_t r = esp_rom_get_reset_reason(0);
    if (cold_start(r) && bs->factory.size != 0) {
        ESP_LOGI(TAG, "power on (reset %d): starting the menu", (int)r);
        return FACTORY_INDEX;
    }
    return bootloader_utility_get_selected_boot_partition(bs);
}

void __attribute__((noreturn)) call_start_cpu0(void)
{
    if (bootloader_init() != ESP_OK) {
        bootloader_reset();
    }

#ifdef CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP
    bootloader_utility_load_boot_image_from_deep_sleep();
#endif

    bootloader_state_t bs = {0};
    int boot_index = select_partition_number(&bs);
    if (boot_index == INVALID_INDEX) {
        bootloader_reset();
    }
    // Falls back towards the factory app if the chosen slot holds no valid app.
    bootloader_utility_load_boot_image(&bs, boot_index);
}

#if CONFIG_LIBC_NEWLIB
// Return global reent struct if any newlib functions are linked to bootloader
struct _reent *__getreent(void)
{
    return _GLOBAL_REENT;
}
#endif
