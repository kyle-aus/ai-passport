// battery.c - background task that polls the CW2017 fuel gauge through the BSP.
#include "battery.h"
#include "bsp_battery.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_MS     2000
#define INIT_TRIES  3

static const char *TAG = "batt";
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static batt_state_t s_state = { .soc = -1, .mv = -1, .level = BATT_UNKNOWN };

static void batt_task(void *arg)
{
    // Init writes the cell profile if needed and waits up to ~5 s for the first
    // reading, so it runs here instead of delaying the game. ESP_ERR_TIMEOUT is
    // the BSP's soft-degraded mode: readings work and settle by themselves.
    esp_err_t e = ESP_FAIL;
    for (int i = 0; i < INIT_TRIES; i++) {
        e = bsp_battery_init();
        if (e == ESP_OK || e == ESP_ERR_TIMEOUT || e == ESP_ERR_NOT_FOUND) break;
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
    if (e != ESP_OK && e != ESP_ERR_TIMEOUT) {
        ESP_LOGW(TAG, "fuel gauge unavailable (%s); battery indicator hidden", esp_err_to_name(e));
        vTaskDelete(NULL);
        return;
    }

    batt_filter_t f;
    batt_filter_init(&f);
    for (;;) {
        int soc = bsp_battery_soc();
        int mv = bsp_battery_mv();
        bool usb = usb_serial_jtag_is_connected();
        batt_level_t level = batt_filter_update(&f, soc, usb);
        taskENTER_CRITICAL(&s_mux);
        s_state = (batt_state_t){ .soc = f.soc, .mv = mv, .usb = usb, .level = level };
        taskEXIT_CRITICAL(&s_mux);
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void batt_start(void)
{
    if (xTaskCreate(batt_task, "batt", 3072, NULL, 2, NULL) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the battery task");
    }
}

batt_state_t batt_get(void)
{
    taskENTER_CRITICAL(&s_mux);
    batt_state_t b = s_state;
    taskEXIT_CRITICAL(&s_mux);
    return b;
}
