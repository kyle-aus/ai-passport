// sfx.c - one audio task owns the ES8311: it reads the mic in 10 ms frames
// (which also paces the loop) and, while a sound is playing, synthesizes and
// writes 10 ms of 8-bit style audio per frame.
//
// The ESP32-C3 cannot run Espressif's speech recognition, so "say jump" is a
// loudness onset detector: any short loud sound (a word, a clap) after a moment
// of quiet triggers a jump. The mic is ignored while the game's own sounds play.
#include "sfx.h"

#include <stdbool.h>
#include <stdlib.h>
#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "sfx";

#define RATE         16000
#define FRAME        160            // 10 ms
#define VOLUME       75             // codec output volume, %
#define AMP          7000           // per-channel peak; two channels never clip
#define GATE_US      250000         // ignore the mic this long after our own sound

// Voice trigger tuning (mean absolute amplitude after DC removal).
#define MIC_ABS_MIN  250            // never trigger below this
#define MIC_MUL      4              // ... or below 4x the ambient noise floor
#define MIC_ON_FRAMES 2             // 20 ms above threshold = a sound, not a click
#define MIC_QUIET_FRAMES 5          // 50 ms of quiet re-arms the trigger

enum { W_SQ50, W_SQ25, W_SQ12, W_TRI, W_NOISE };

typedef struct {
    uint8_t wave;
    uint16_t f0, f1, ms;            // frequency sweeps linearly f0 -> f1
    uint8_t v0, v1;                 // volume ramps v0 -> v1 (0..255)
} seg_t;

#define N(a) (sizeof(a) / sizeof((a)[0]))

static const seg_t SND_START[] = {
    {W_SQ25, 523, 523, 60, 170, 170}, {W_SQ25, 659, 659, 60, 170, 170}, {W_SQ25, 1047, 1047, 140, 190, 0},
};
static const seg_t SND_JUMP[] = {
    {W_SQ25, 300, 850, 120, 190, 110},
};
static const seg_t SND_LAND[] = {
    {W_NOISE, 2600, 700, 55, 150, 0},
};
static const seg_t SND_SCORE[] = {
    {W_SQ12, 1047, 1047, 55, 160, 160}, {W_SQ12, 1568, 1568, 150, 180, 0},
};
static const seg_t SND_HIGH[] = {
    {W_SQ50, 523, 523, 90, 150, 150}, {W_SQ50, 659, 659, 90, 150, 150}, {W_SQ50, 784, 784, 90, 150, 150},
    {W_SQ50, 1047, 1047, 120, 170, 170}, {W_SQ50, 784, 784, 80, 140, 140}, {W_SQ50, 1047, 1047, 320, 190, 0},
};
static const seg_t SND_DIE[] = {
    {W_NOISE, 3000, 300, 120, 220, 90}, {W_SQ50, 466, 466, 120, 170, 160}, {W_SQ50, 392, 392, 120, 165, 150},
    {W_SQ50, 330, 330, 120, 160, 140}, {W_SQ50, 262, 131, 420, 160, 0},
};

// Battery alerts: a falling two-tone warning, an urgent triple beep, a rising chime.
static const seg_t SND_BATT_LOW[] = {
    {W_SQ50, 880, 880, 120, 160, 160}, {W_SQ50, 880, 880, 50, 0, 0}, {W_SQ50, 587, 587, 220, 160, 0},
};
static const seg_t SND_BATT_CRIT[] = {
    {W_SQ25, 988, 988, 90, 190, 190}, {W_SQ25, 988, 988, 60, 0, 0}, {W_SQ25, 988, 988, 90, 190, 190},
    {W_SQ25, 988, 988, 60, 0, 0}, {W_SQ25, 988, 988, 200, 190, 0},
};
static const seg_t SND_BATT_FULL[] = {
    {W_SQ12, 784, 784, 80, 150, 150}, {W_SQ12, 988, 988, 80, 150, 150}, {W_SQ12, 1175, 1175, 80, 160, 160},
    {W_SQ12, 1568, 1568, 300, 170, 0},
};

typedef struct {
    const seg_t *seg;               // NULL = silent
    uint8_t n, i;
    uint32_t pos, len, phase;
    uint16_t lfsr;
} voice_t;

static voice_t s_ch[2];             // 0: jump/land/die, 1: jingles
static QueueHandle_t s_q;
static void (*s_on_voice)(void);
static volatile int s_env, s_floor, s_thr = MIC_ABS_MIN, s_level;

static void voice_start(voice_t *v, const seg_t *s, int n)
{
    v->seg = s;
    v->n = (uint8_t)n;
    v->i = 0;
    v->pos = 0;
    v->len = s[0].ms * (RATE / 1000);
    if (!v->lfsr) v->lfsr = 0x4001;
}

static void start_sfx(uint8_t id)
{
    switch (id) {
    case SFX_START: voice_start(&s_ch[1], SND_START, N(SND_START)); break;
    case SFX_JUMP:  voice_start(&s_ch[0], SND_JUMP, N(SND_JUMP)); break;
    case SFX_LAND:  voice_start(&s_ch[0], SND_LAND, N(SND_LAND)); break;
    case SFX_SCORE: voice_start(&s_ch[1], SND_SCORE, N(SND_SCORE)); break;
    case SFX_HIGH:  voice_start(&s_ch[1], SND_HIGH, N(SND_HIGH)); break;
    case SFX_DIE:   s_ch[1].seg = NULL; voice_start(&s_ch[0], SND_DIE, N(SND_DIE)); break;
    case SFX_BATT_LOW:  voice_start(&s_ch[1], SND_BATT_LOW, N(SND_BATT_LOW)); break;
    case SFX_BATT_CRIT: voice_start(&s_ch[1], SND_BATT_CRIT, N(SND_BATT_CRIT)); break;
    case SFX_BATT_FULL: voice_start(&s_ch[1], SND_BATT_FULL, N(SND_BATT_FULL)); break;
    }
}

static int32_t voice_next(voice_t *v)
{
    if (!v->seg) return 0;
    const seg_t *s = &v->seg[v->i];
    int32_t pos = (int32_t)v->pos, len = (int32_t)v->len;
    int32_t f = s->f0 + ((int32_t)s->f1 - s->f0) * pos / len;
    int32_t vol = s->v0 + ((int32_t)s->v1 - s->v0) * pos / len;
    uint32_t prev = v->phase;
    v->phase += (uint32_t)f * 268435u;               // 2^32 / 16000 per Hz
    int32_t amp = vol * AMP / 255, out;
    switch (s->wave) {
    case W_SQ50: out = v->phase < 0x80000000u ? amp : -amp; break;
    case W_SQ25: out = v->phase < 0x40000000u ? amp : -amp; break;
    case W_SQ12: out = v->phase < 0x20000000u ? amp : -amp; break;
    case W_TRI: {
        int32_t p = (int32_t)(v->phase >> 16);
        int32_t t = p < 32768 ? p * 2 - 32768 : (65535 - p) * 2 - 32768;
        out = t * amp / 32768;
        break;
    }
    default:                                          // 15-bit LFSR noise, clocked at f
        if (v->phase < prev) {
            uint16_t b = (v->lfsr ^ (v->lfsr >> 1)) & 1;
            v->lfsr = (uint16_t)((v->lfsr >> 1) | (b << 14));
        }
        out = (v->lfsr & 1) ? amp : -amp;
        break;
    }
    if (++v->pos >= v->len) {
        v->pos = 0;
        if (++v->i >= v->n) v->seg = NULL;
        else v->len = v->seg[v->i].ms * (RATE / 1000);
    }
    return out;
}

static void synth(int16_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        int32_t x = voice_next(&s_ch[0]) + voice_next(&s_ch[1]);
        out[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
}

static void mic_process(const int16_t *x, int n, bool gated)
{
    static int32_t dc_q8;
    static int frames, above, quiet;
    static bool armed;

    int32_t sum = 0;
    for (int i = 0; i < n; i++) {
        dc_q8 += (((int32_t)x[i] << 8) - dc_q8) >> 9;
        sum += abs(x[i] - (dc_q8 >> 8));
    }
    int env = (int)(sum / n);
    s_env = env;

    if (frames < 30) {                                // learn the room for the first 300 ms
        s_floor = frames ? (s_floor * frames + env) / (frames + 1) : env;
        frames++;
        return;
    }
    int thr = s_floor * MIC_MUL;
    if (thr < MIC_ABS_MIN) thr = MIC_ABS_MIN;
    s_thr = thr;
    s_level = env * 100 / thr;

    if (gated) {                                      // our own sound + its echo
        above = 0;
        quiet = 0;
        armed = false;
        return;
    }
    if (env < s_floor * 2) {                          // track the ambient floor slowly
        int d = (env - s_floor) / 32;
        s_floor += d ? d : (env > s_floor ? 1 : env < s_floor ? -1 : 0);
    }
    if (env > thr) {
        quiet = 0;
        if (++above == MIC_ON_FRAMES && armed) {
            armed = false;
            if (s_on_voice) s_on_voice();
        }
    } else {
        above = 0;
        if (env < thr * 2 / 3 && ++quiet >= MIC_QUIET_FRAMES) armed = true;
    }
}

static void audio_task(void *arg)
{
    static int16_t mic[FRAME], out[FRAME];
    if (bsp_audio_set_format(RATE, 16, 1) != ESP_OK) {
        ESP_LOGE(TAG, "codec format failed; running without sound");
        vTaskDelete(NULL);
    }
    bsp_audio_set_volume(VOLUME);
    int64_t last_play = -GATE_US;
    bool playing = false;
    for (;;) {
        if (bsp_audio_read(mic, sizeof(mic)) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        uint8_t id;
        while (xQueueReceive(s_q, &id, 0) == pdTRUE) start_sfx(id);

        bool active = s_ch[0].seg || s_ch[1].seg;
        if (active) {
            // Starting from silence, queue 20 ms so the DMA never runs dry mid-sound.
            for (int k = playing ? 1 : 2; k > 0; k--) {
                synth(out, FRAME);
                bsp_audio_write(out, sizeof(out));
            }
            playing = true;
            last_play = esp_timer_get_time();
        } else {
            playing = false;
        }
        mic_process(mic, FRAME, active || esp_timer_get_time() - last_play < GATE_US);
    }
}

esp_err_t sfx_init(void (*on_voice)(void))
{
    s_on_voice = on_voice;
    s_q = xQueueCreate(8, sizeof(uint8_t));
    if (!s_q) return ESP_ERR_NO_MEM;
    esp_err_t e = bsp_audio_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "audio init failed: %s", esp_err_to_name(e));
        return e;
    }
    if (xTaskCreate(audio_task, "sfx", 4096, NULL, 6, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void sfx_play(sfx_id_t id)
{
    uint8_t v = (uint8_t)id;
    if (s_q) xQueueSend(s_q, &v, 0);
}

int sfx_mic_level(void)
{
    return s_level;
}

void sfx_mic_stats(int *env, int *floor, int *thr)
{
    *env = s_env;
    *floor = s_floor;
    *thr = s_thr;
}
