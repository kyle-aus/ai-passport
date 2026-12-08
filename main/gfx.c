// gfx.c - strip renderer: the frame is drawn 40 rows at a time into two DMA
// buffers, so one strip is being sent over SPI while the next one is drawn.
#include "gfx.h"

#include <string.h>
#include "bsp_display.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "gfx";

static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_buf[2];
static SemaphoreHandle_t s_free;   // counts strip buffers not owned by the SPI DMA
static int s_next;

static bool IRAM_ATTR on_trans_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *ed, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_free, &woken);
    return woken == pdTRUE;
}

esp_err_t gfx_init(bool flip)
{
    esp_err_t e = bsp_display_init();
    if (e != ESP_OK) return e;
    s_panel = bsp_display_panel();
    for (int i = 0; i < 2; i++) {
        s_buf[i] = heap_caps_malloc(SCR_W * STRIP_H * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        if (!s_buf[i]) return ESP_ERR_NO_MEM;
    }
    s_free = xSemaphoreCreateCounting(2, 2);
    if (!s_free) return ESP_ERR_NO_MEM;
    const esp_lcd_panel_io_callbacks_t cbs = { .on_color_trans_done = on_trans_done };
    e = esp_lcd_panel_io_register_event_callbacks(bsp_display_io(), &cbs, NULL);
    if (e != ESP_OK) return e;
    gfx_set_flip(flip);
    bsp_display_backlight(90);
    ESP_LOGI(TAG, "display ready, landscape %s", flip ? "(flipped)" : "");
    return ESP_OK;
}

void gfx_set_flip(bool flip)
{
    // Let in-flight strips finish before changing the scan direction.
    xSemaphoreTake(s_free, portMAX_DELAY);
    xSemaphoreTake(s_free, portMAX_DELAY);
    esp_lcd_panel_swap_xy(s_panel, true);
    esp_lcd_panel_mirror(s_panel, !flip, flip);
    xSemaphoreGive(s_free);
    xSemaphoreGive(s_free);
}

void gfx_present(gfx_render_fn fn, void *ctx)
{
    for (int y = 0; y < SCR_H; y += STRIP_H) {
        xSemaphoreTake(s_free, portMAX_DELAY);
        strip_t s = { .px = s_buf[s_next], .y0 = y, .y1 = y + STRIP_H };
        fn(&s, ctx);
        if (esp_lcd_panel_draw_bitmap(s_panel, 0, y, SCR_W, y + STRIP_H, s.px) != ESP_OK) {
            xSemaphoreGive(s_free);   // nothing queued, so no completion will return the buffer
        }
        s_next ^= 1;
    }
}

void gfx_fill_rect(strip_t *s, int x, int y, int w, int h, uint16_t c)
{
    int x0 = x < 0 ? 0 : x, x1 = x + w > SCR_W ? SCR_W : x + w;
    int y0 = y < s->y0 ? s->y0 : y, y1 = y + h > s->y1 ? s->y1 : y + h;
    if (x0 >= x1 || y0 >= y1) return;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *p = s->px + (yy - s->y0) * SCR_W + x0;
        for (int n = x1 - x0; n > 0; n--) *p++ = c;
    }
}

void gfx_sprite(strip_t *s, const sprite_t *sp, int x, int y, int shift)
{
    int w = sp->w << shift, h = sp->h << shift;
    if (y >= s->y1 || y + h <= s->y0 || x >= SCR_W || x + w <= 0) return;
    int ys = y < s->y0 ? s->y0 : y, ye = y + h > s->y1 ? s->y1 : y + h;
    int xs = x < 0 ? 0 : x, xe = x + w > SCR_W ? SCR_W : x + w;
    for (int py = ys; py < ye; py++) {
        const uint8_t *row = sp->idx + ((py - y) >> shift) * sp->w;
        uint16_t *dst = s->px + (py - s->y0) * SCR_W;
        for (int px = xs; px < xe; px++) {
            uint8_t i = row[(px - x) >> shift];
            if (i) dst[px] = sp->pal[i];
        }
    }
}

// 5x7 font, one byte per row, bit 4 = leftmost column.
static const uint8_t FONT[][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 0 1
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, // 2 3
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 4 5
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 6 7
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 8 9
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // A B
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, // C D
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // E F
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // G H
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // I J
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // K L
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11}, // M N
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // O P
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // Q R
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // S T
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // U V
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // W X
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // Y Z
    {0,0,0,0,0,0,0},                      {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, // ' ' !
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // : -
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, // . %
};

static int glyph(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return 10 + c - 'A';
    if (c >= 'a' && c <= 'z') return 10 + c - 'a';
    switch (c) {
    case '!': return 37;
    case ':': return 38;
    case '-': return 39;
    case '.': return 40;
    case '%': return 41;
    default:  return 36;
    }
}

int gfx_text_w(const char *t, int scale)
{
    int n = (int)strlen(t);
    return n ? n * 6 * scale - scale : 0;
}

void gfx_text(strip_t *s, const char *t, int x, int y, int scale, uint16_t c)
{
    if (y >= s->y1 || y + 7 * scale <= s->y0) return;
    for (; *t; t++, x += 6 * scale) {
        const uint8_t *g = FONT[glyph(*t)];
        for (int r = 0; r < 7; r++) {
            for (int col = 0; col < 5; col++) {
                if (g[r] & (0x10 >> col)) gfx_fill_rect(s, x + col * scale, y + r * scale, scale, scale, c);
            }
        }
    }
}

void gfx_text_shadow(strip_t *s, const char *t, int x, int y, int scale, uint16_t c, uint16_t shadow)
{
    int o = scale > 1 ? scale / 2 : 1;
    gfx_text(s, t, x + o, y + o, scale, shadow);
    gfx_text(s, t, x, y, scale, c);
}
