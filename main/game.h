// game.h - "Dino Hop", an original endless runner for the FoloToy AI Passport.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "battery.h"
#include "gfx.h"

#define TICK_HZ 60

enum { IN_BTN = 0, IN_VOICE = 1 };

typedef struct {
    uint8_t kind;   // IN_BTN or IN_VOICE
    uint8_t btn;    // bsp_btn_t
    uint8_t ev;     // bsp_btn_ev_t
} input_ev_t;

void game_init(uint32_t hi, bool flip);
void game_input(const input_ev_t *e);
void game_tick(void);                       // fixed 1/60 s step
void game_frame_begin(void);                // once per frame, before gfx_present
void game_render(strip_t *s, void *ctx);    // gfx_render_fn
bool game_on_title(void);
void game_battery(batt_state_t b);          // once per frame: indicator + alerts
