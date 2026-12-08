// sfx.h - 8-bit sound effects on the ES8311 speaker + "shout to jump" on its mic.
#pragma once

#include "esp_err.h"

typedef enum {
    SFX_START,
    SFX_JUMP,
    SFX_LAND,
    SFX_SCORE,
    SFX_HIGH,
    SFX_DIE,
    SFX_BATT_LOW,       // battery dropped to LOW
    SFX_BATT_CRIT,      // battery dropped to CRITICAL
    SFX_BATT_FULL,      // battery finished charging
} sfx_id_t;

// Starts the audio task. on_voice() is called (from the audio task) each time a
// short loud sound such as "jump!" is heard. Game sounds never trigger it.
esp_err_t sfx_init(void (*on_voice)(void));
void sfx_play(sfx_id_t id);

int sfx_mic_level(void);                             // 100 = voice trigger threshold
void sfx_mic_stats(int *env, int *floor, int *thr);  // for tuning over the USB log
