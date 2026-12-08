// main.c - Dino Hop for the FoloToy AI Passport (ESP32-C3).
// Buttons and the mic feed one input queue; the game advances in fixed 60 Hz
// ticks and redraws at up to 30 fps.
#include <stdbool.h>
#include "bsp_button.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "game.h"
#include "gfx.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sfx.h"

static const char *TAG = "main";
static QueueHandle_t s_evq;

static void on_button(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    input_ev_t e = { .kind = IN_BTN, .btn = (uint8_t)btn, .ev = (uint8_t)ev };
    xQueueSend(s_evq, &e, 0);
}

static void on_voice(void)
{
    input_ev_t e = { .kind = IN_VOICE };
    xQueueSend(s_evq, &e, 0);
}

void app_main(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    uint32_t hi = 0;
    uint32_t flip = 0;
    nvs_handle_t h;
    if (nvs_open("dino", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "hi", &hi);
        nvs_get_u32(h, "flip", &flip);
        nvs_close(h);
    }

    s_evq = xQueueCreate(16, sizeof(input_ev_t));
    game_init(hi, flip != 0);
    ESP_ERROR_CHECK(gfx_init(flip != 0));
    if (bsp_button_init(on_button, NULL) != ESP_OK) ESP_LOGE(TAG, "buttons unavailable");
    if (sfx_init(on_voice) != ESP_OK) ESP_LOGE(TAG, "sound unavailable");
    batt_start();                                   // after audio: it shares the I2C bus
    ESP_LOGI(TAG, "Dino Hop ready, best %lu", (unsigned long)hi);

    const int64_t t0 = esp_timer_get_time();
    uint64_t ticks_done = 0;
    TickType_t wake = xTaskGetTickCount();
    int64_t stat_t = t0;
    int frames = 0;

    for (;;) {
        input_ev_t ev;
        while (xQueueReceive(s_evq, &ev, 0) == pdTRUE) game_input(&ev);
        game_battery(batt_get());

        uint64_t due = (uint64_t)(esp_timer_get_time() - t0) * TICK_HZ / 1000000;
        for (int n = 0; ticks_done < due && n < 4; n++, ticks_done++) game_tick();
        if (ticks_done < due) ticks_done = due;       // drop backlog after a long stall

        game_frame_begin();
        gfx_present(game_render, NULL);
        frames++;

        int64_t now = esp_timer_get_time();
        if (now - stat_t >= 2000000) {
            if (usb_serial_jtag_is_connected()) {       // never block on logs when on battery
                int env, floor, thr;
                sfx_mic_stats(&env, &floor, &thr);
                batt_state_t b = batt_get();
                ESP_LOGI(TAG, "fps %d | mic env %d floor %d trigger %d | batt %d%% %d mV usb %d level %d | heap %u min %u",
                         frames / 2, env, floor, thr, b.soc, b.mv, b.usb, b.level,
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
            }
            frames = 0;
            stat_t = now;
        }
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(33));
    }
}
