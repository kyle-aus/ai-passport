// gfx.h - landscape 320x240 strip renderer for the Passport's ST7789 panel.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define SCR_W   320
#define SCR_H   240
#define STRIP_H 40          // 320x40x2 = 25.6 KB per DMA strip, two strips in flight

// RGB565 already byte-swapped: the ST7789 takes big-endian pixels over SPI.
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) | ((g) >> 5)) | \
                                 (((((g) & 0x1C) << 3) | ((b) >> 3)) << 8)))

// One horizontal band of the screen: rows [y0, y1), SCR_W pixels per row.
typedef struct {
    uint16_t *px;
    int y0, y1;
} strip_t;

// Palette-indexed sprite; index 0 is transparent.
typedef struct {
    uint8_t w, h;
    const uint8_t *idx;
    const uint16_t *pal;
} sprite_t;

typedef void (*gfx_render_fn)(strip_t *s, void *ctx);

esp_err_t gfx_init(bool flip);
void gfx_set_flip(bool flip);                       // rotate the landscape view 180 degrees
void gfx_present(gfx_render_fn fn, void *ctx);      // render + send one full frame

void gfx_fill_rect(strip_t *s, int x, int y, int w, int h, uint16_t c);
void gfx_sprite(strip_t *s, const sprite_t *sp, int x, int y, int shift);   // scale = 1 << shift
void gfx_text(strip_t *s, const char *t, int x, int y, int scale, uint16_t c);
void gfx_text_shadow(strip_t *s, const char *t, int x, int y, int scale, uint16_t c, uint16_t shadow);
int gfx_text_w(const char *t, int scale);
