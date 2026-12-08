// main.c - app menu for the FoloToy AI Passport (ESP32-C3).
//
// Lives in the factory partition. The bootloader (bootloader_components/main)
// starts it on every power-on; it lists the apps installed in ota_0..ota_3,
// and OK makes the chosen one the boot app and restarts into it. Until the
// next power-on every reset (deep-sleep wake, crash) goes back to that app.
#include <stdio.h>
#include <string.h>
#include "applist.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "gfx.h"

static const char *TAG = "menu";

#define MAX_SLOTS      4
#define NAME_LEN       32
#define DIM_AFTER_US   (30 * 1000000LL)
#define OFF_AFTER_US   (60 * 1000000LL)
#define BL_ON          90
#define BL_DIM         15

#define CARD_X         10
#define CARD_W         220
#define CARD_H         46
#define CARD_Y0        78
#define CARD_STEP      54

#define C_BG           RGB(14, 18, 38)
#define C_STAR         RGB(90, 104, 160)
#define C_STAR_HI      RGB(200, 210, 255)
#define C_TITLE        RGB(255, 196, 64)
#define C_SUB          RGB(130, 145, 200)
#define C_CARD         RGB(32, 40, 74)
#define C_CARD_TXT     RGB(205, 214, 238)
#define C_BADGE        RGB(58, 70, 120)
#define C_EMPTY        RGB(22, 28, 54)
#define C_EMPTY_TXT    RGB(72, 82, 116)
#define C_SEL          RGB(255, 196, 64)
#define C_SEL_TXT      RGB(42, 26, 8)
#define C_WHITE        RGB(255, 255, 255)

typedef struct {
    const esp_partition_t *part;
    bool valid;
    char name[NAME_LEN];
} slot_t;

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t ev;
} btn_ev_t;

static slot_t s_slot[MAX_SLOTS];
static int s_count;          // app slots in the partition table
static int s_valid;          // ... that hold an app
static int s_sel = -1;       // selected slot index, -1 = none
static int s_last = -1;      // slot the device would boot without the menu
static uint32_t s_frame;
static const char *s_status;
static QueueHandle_t s_evq;

static void on_button(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    btn_ev_t e = { btn, ev };
    xQueueSend(s_evq, &e, 0);
}

static void scan_slots(void)
{
    static char list[1024];
    size_t list_len = 0;
    const esp_partition_t *al = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "applist");
    if (al) {
        list_len = al->size < sizeof list ? al->size : sizeof list;
        if (esp_partition_read(al, 0, list, list_len) != ESP_OK) list_len = 0;
    }

    const esp_partition_t *boot = esp_ota_get_boot_partition();
    for (int i = 0; i < MAX_SLOTS; i++) {
        const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                            ESP_PARTITION_SUBTYPE_APP_OTA_MIN + i, NULL);
        if (!p) break;
        slot_t *s = &s_slot[s_count++];
        s->part = p;
        esp_app_desc_t d;
        s->valid = esp_ota_get_partition_description(p, &d) == ESP_OK;
        if (!s->valid) continue;
        s_valid++;
        if (!applist_lookup(list, list_len, p->label, s->name, sizeof s->name) &&
            !applist_pretty_project(d.project_name, s->name, sizeof s->name)) {
            snprintf(s->name, sizeof s->name, "APP %d", i + 1);
        }
        if (boot && boot->address == p->address) s_last = s_count - 1;
        ESP_LOGI(TAG, "%s @0x%06lx: %s (%s, IDF %s)", p->label, (unsigned long)p->address,
                 s->name, d.project_name, d.idf_ver);
    }
    if (s_last >= 0) {
        s_sel = s_last;
    } else {
        for (int i = 0; i < s_count; i++) {
            if (s_slot[i].valid) { s_sel = i; break; }
        }
    }
}

static void move_sel(int dir)
{
    if (s_valid == 0) return;
    int i = s_sel;
    do {
        i = (i + dir + s_count) % s_count;
    } while (!s_slot[i].valid);
    s_sel = i;
}

static void text_c(strip_t *s, const char *t, int y, int scale, uint16_t c)
{
    gfx_text(s, t, (SCR_W - gfx_text_w(t, scale)) / 2, y, scale, c);
}

// Filled box with 2-pixel bevelled corners.
static void box(strip_t *s, int x, int y, int w, int h, uint16_t c)
{
    gfx_fill_rect(s, x + 2, y, w - 4, 1, c);
    gfx_fill_rect(s, x + 1, y + 1, w - 2, 1, c);
    gfx_fill_rect(s, x, y + 2, w, h - 4, c);
    gfx_fill_rect(s, x + 1, y + h - 2, w - 2, 1, c);
    gfx_fill_rect(s, x + 2, y + h - 1, w - 4, 1, c);
}

static void draw_stars(strip_t *s)
{
    uint32_t r = 0x2545F491;
    for (int i = 0; i < 28; i++) {
        r = r * 1664525u + 1013904223u;
        int x = (int)(r >> 8) % SCR_W;
        r = r * 1664525u + 1013904223u;
        int y = (int)(r >> 8) % SCR_H;
        bool hi = ((s_frame / 12 + (uint32_t)i * 7) % 23) == 0;   // a few twinkle at a time
        gfx_fill_rect(s, x, y, hi ? 2 : 1, hi ? 2 : 1, hi ? C_STAR_HI : C_STAR);
    }
}

static void draw_card(strip_t *s, int i)
{
    const slot_t *sl = &s_slot[i];
    int y = CARD_Y0 + i * CARD_STEP;
    if (y >= s->y1 || y + CARD_H <= s->y0) return;
    bool sel = i == s_sel;
    bool blink = sel && s_status && (s_frame / 3) % 2;   // launching: flash the card

    uint16_t fill = !sl->valid ? C_EMPTY : sel ? C_SEL : C_CARD;
    uint16_t txt = !sl->valid ? C_EMPTY_TXT : sel ? C_SEL_TXT : C_CARD_TXT;
    if (blink) fill = C_WHITE;
    if (sel) box(s, CARD_X - 2, y - 2, CARD_W + 4, CARD_H + 4, C_WHITE);
    box(s, CARD_X, y, CARD_W, CARD_H, fill);

    char num[2] = { (char)('1' + i), 0 };
    int bx = CARD_X + 8, by = y + 10;
    box(s, bx, by, 26, 26, !sl->valid ? C_EMPTY : sel ? C_SEL_TXT : C_BADGE);
    gfx_text(s, num, bx + 8, by + 6, 2, !sl->valid ? C_EMPTY_TXT : sel ? C_SEL : C_WHITE);

    int tx = CARD_X + 44, avail = CARD_W - 44 - 4;
    if (!sl->valid) {
        gfx_text(s, "EMPTY", tx, y + 20, 1, txt);
        return;
    }
    int scale = gfx_text_w(sl->name, 2) <= avail ? 2 : 1;
    char name[NAME_LEN];
    snprintf(name, sizeof name, "%s", sl->name);
    name[(avail + 1) / 6 < NAME_LEN ? (avail + 1) / 6 : NAME_LEN - 1] = '\0';   // clip at scale 1
    bool sub = i == s_last;
    int ty = sub ? y + 10 : y + (CARD_H - 7 * scale) / 2;
    gfx_text(s, name, tx, ty, scale, txt);
    if (sub) gfx_text(s, "LAST PLAYED", tx, y + 30, 1, sel ? C_SEL_TXT : C_SUB);
}

static void render(strip_t *s, void *ctx)
{
    gfx_fill_rect(s, 0, s->y0, SCR_W, STRIP_H, C_BG);
    draw_stars(s);
    if (s->y0 < 70) {
        text_c(s, "GAMES", 20, 4, C_TITLE);
        text_c(s, "AI PASSPORT", 56, 1, C_SUB);
    }
    if (s_valid == 0) {
        text_c(s, "NO GAMES YET", 120, 2, C_CARD_TXT);
        text_c(s, "ON YOUR COMPUTER, RUN:", 160, 1, C_SUB);
        text_c(s, "PASSPORT INSTALL <APP>", 176, 1, C_WHITE);
        return;
    }
    for (int i = 0; i < s_count; i++) draw_card(s, i);
    if (s_status) text_c(s, s_status, 298, 1, C_WHITE);
    else text_c(s, "UP/DOWN: CHOOSE   OK: PLAY", 298, 1, C_SUB);
}

static void launch(void)
{
    if (s_sel < 0 || !s_slot[s_sel].valid) return;
    const slot_t *sl = &s_slot[s_sel];
    static char msg[48];
    snprintf(msg, sizeof msg, "STARTING %s...", sl->name);
    s_status = msg;
    for (int i = 0; i < 6; i++) {                       // ~200 ms of feedback while otadata is written
        gfx_present(render, NULL);
        s_frame++;
        vTaskDelay(pdMS_TO_TICKS(33));
    }
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (!boot || boot->address != sl->part->address) {  // otadata is only rewritten on a change
        esp_err_t e = esp_ota_set_boot_partition(sl->part);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "can't select %s: %s", sl->part->label, esp_err_to_name(e));
            s_status = "THAT APP WON'T START - REINSTALL IT";
            return;
        }
    }
    ESP_LOGI(TAG, "starting %s from %s", sl->name, sl->part->label);
    bsp_display_backlight(0);
    esp_restart();
}

void app_main(void)
{
    s_evq = xQueueCreate(16, sizeof(btn_ev_t));
    scan_slots();
    ESP_ERROR_CHECK(gfx_init());
    gfx_present(render, NULL);                          // draw before the backlight comes on
    bsp_display_backlight(BL_ON);
    if (bsp_button_init(on_button, NULL) != ESP_OK) ESP_LOGE(TAG, "buttons unavailable");
    ESP_LOGI(TAG, "menu ready: %d of %d slots used", s_valid, s_count);

    int64_t last_input = esp_timer_get_time();
    int bl = BL_ON;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        btn_ev_t e;
        while (xQueueReceive(s_evq, &e, 0) == pdTRUE) {
            if (e.ev != BSP_BTN_PRESS) continue;
            last_input = esp_timer_get_time();
            if (bl != BL_ON) {                          // first press only wakes the screen
                bl = BL_ON;
                bsp_display_backlight(bl);
                continue;
            }
            if (s_status && strncmp(s_status, "STARTING", 8) != 0) s_status = NULL;
            if (e.btn == BSP_BTN_UP) move_sel(-1);
            else if (e.btn == BSP_BTN_DOWN) move_sel(1);
            else if (e.btn == BSP_BTN_OK) launch();
        }

        int64_t idle = esp_timer_get_time() - last_input;
        int want = idle >= OFF_AFTER_US ? 0 : idle >= DIM_AFTER_US ? BL_DIM : BL_ON;
        if (want != bl) {
            bl = want;
            bsp_display_backlight(bl);
        }
        if (bl > 0) gfx_present(render, NULL);
        s_frame++;
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(bl > 0 ? 33 : 100));
    }
}
