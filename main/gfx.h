// gfx.h - portrait 240x320 strip renderer for the Passport's ST7789 panel.
#pragma once

#include <stdint.h>
#include "esp_err.h"

#define SCR_W   240
#define SCR_H   320
#define STRIP_H 40          // 240x40x2 = 19.2 KB per DMA strip, two strips in flight

// RGB565 already byte-swapped: the ST7789 takes big-endian pixels over SPI.
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) | ((g) >> 5)) | \
                                 (((((g) & 0x1C) << 3) | ((b) >> 3)) << 8)))

// One horizontal band of the screen: rows [y0, y1), SCR_W pixels per row.
typedef struct {
    uint16_t *px;
    int y0, y1;
} strip_t;

typedef void (*gfx_render_fn)(strip_t *s, void *ctx);

esp_err_t gfx_init(void);
void gfx_present(gfx_render_fn fn, void *ctx);      // render + send one full frame

void gfx_fill_rect(strip_t *s, int x, int y, int w, int h, uint16_t c);
void gfx_text(strip_t *s, const char *t, int x, int y, int scale, uint16_t c);
int gfx_text_w(const char *t, int scale);
