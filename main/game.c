// game.c - "Dino Hop": jump the rocks, logs and crystals for as long as you can.
// All art is original: a hand-made 22x17 dino (drawn 2x) and procedurally
// generated obstacles and scenery.
#include "game.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bsp_button.h"
#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "sfx.h"

static const char *TAG = "game";

#define GROUND_Y      204
#define DINO_X        34
#define DINO_W        22
#define DINO_H        17
#define DINO_SHIFT    1             // drawn at 2x: 44x34 px
#define GRAV_Q8       106           // px/tick^2 (Q8)
#define JUMP_V_Q8     1980          // ~72 px apex, ~0.62 s in the air
#define SPEED0_Q8     640           // 2.5 px/tick = 150 px/s
#define SPEEDMAX_Q8   1536          // 6 px/tick   = 360 px/s
#define JUMP_BUFFER   9             // a press up to 150 ms before landing still jumps
#define DEAD_LOCK     45            // 0.75 s before "retry" is accepted
#define MAX_OBS       8
#define MAX_DUST      10
#define MAP_N         512
#define SUN_X         252
#define SUN_Y         60
#define SUN_R         20
#define SUN_CORE      14
#define CLOUD_W       44
#define CLOUD_H       18

typedef enum { ST_TITLE, ST_RUN, ST_DEAD } state_t;
typedef enum { OB_ROCK_S, OB_ROCK_L, OB_CRYSTAL, OB_LOG, OB_TYPES } ob_type_t;
enum { FR_RUN_A, FR_RUN_B, FR_JUMP, FR_DEAD, FR_COUNT };

typedef struct { bool on; int32_t x_q8; uint8_t type; } obs_t;
typedef struct { int16_t life; int32_t x_q8, y_q8, vx_q8, vy_q8; } dust_t;

static struct {
    state_t st;
    bool flip;
    uint32_t rng;
    uint32_t dist_q8;               // world scroll, drives the parallax layers
    uint32_t run_q8;                // distance this run: speed + score
    int32_t speed_q8;
    int32_t y_q8, vy_q8;            // dino height above the ground
    bool air;
    int jump_buf;
    obs_t ob[MAX_OBS];
    int32_t spawn_q8;
    dust_t dust[MAX_DUST];
    uint32_t score, hi, hi_at_start, hundreds;
    bool announced, new_record;
    int banner, dead_ticks;
    uint32_t ticks;
    int frame;                      // per-frame cache for the renderer
    char hud_score[8], hud_hi[16], hud_batt[16];
    batt_state_t batt;
    int batt_banner;                // ticks left on the in-run battery banner
} g;

// ---------------------------------------------------------------- colours
#define C_SHADOW    RGB(40, 30, 60)
#define C_WHITE     RGB(255, 255, 255)
#define C_PALE      RGB(225, 228, 245)
#define C_GOLD      RGB(255, 214, 80)
#define C_TITLE     RGB(255, 232, 120)
#define C_DIRT_TXT  RGB(110, 70, 36)
#define C_MTN       RGB(126, 112, 188)
#define C_MTN_TOP   RGB(170, 158, 222)
#define C_HILL      RGB(64, 146, 86)
#define C_HILL_TOP  RGB(112, 190, 104)
#define C_SUN       RGB(255, 222, 150)
#define C_SUN_CORE  RGB(255, 246, 214)
#define C_DUST      RGB(240, 214, 164)
#define C_BATT_OK   RGB(110, 220, 110)
#define C_BATT_LOW  RGB(245, 80, 60)

// ---------------------------------------------------------------- dino art
static const uint16_t DINO_PAL[8] = {
    0, RGB(24, 64, 32), RGB(88, 190, 80), RGB(200, 236, 150),
    RGB(255, 255, 255), RGB(16, 16, 16), RGB(255, 140, 40), RGB(255, 140, 150),
};
// K outline, G green, L belly, W eye, B pupil, O back spikes, P cheek
static const char *const DINO_BODY[14] = {
    ".............KKKKKK...",
    "............KGGGGGGK..",
    "............KGGGWWGGK.",
    "............KGGGWBGGGK",
    "............KGGGGGGGGK",
    ".....O.O.O..KGGGGPGGGK",
    "....OOOOOOO.KGGGGGGKKK",
    "...KKKKKKKKKKGGGGGK...",
    ".KKGGGGGGGGGGGGGGK....",
    "KGGGGGGGGGGGGGGLLK....",
    ".KKKGGGGGGGGGGLLLKK...",
    "....KGGGGGGGGGLLLK.K..",
    ".....KGGGGGGGGLLK.....",
    "......KGGGGGGGGK......",
};
static const char *const DINO_LEGS[FR_COUNT][3] = {
    {".......KGGK..KGGK.....", ".......KGGK...KKK.....", ".......KKKK..........."},
    {".......KGGK..KGGK.....", "........KKK..KGGK.....", ".............KKKK....."},
    {".......KGGK..KGGK.....", ".......KGGK..KGGK.....", ".......KKKK..KKKK....."},
    {".......KGGK..KGGK.....", ".......KGGK..KGGK.....", ".......KKKK..KKKK....."},
};
static uint8_t s_dino_px[FR_COUNT][DINO_W * DINO_H];
static sprite_t s_dino[FR_COUNT];

// ---------------------------------------------------------------- obstacle art
static const uint16_t ROCK_PAL[8] = {0, RGB(52, 46, 62), RGB(140, 134, 152), RGB(198, 194, 208), RGB(98, 92, 112)};
static const uint16_t CRYS_PAL[8] = {0, RGB(44, 30, 96), RGB(178, 148, 255), RGB(112, 80, 214), RGB(244, 236, 255)};
static const uint16_t LOG_PAL[8] = {0, RGB(64, 38, 20), RGB(146, 94, 52), RGB(220, 178, 118), RGB(176, 126, 74), RGB(104, 64, 34)};
static uint8_t s_ob_px[OB_TYPES][40 * 40];
static sprite_t s_ob[OB_TYPES];

// ---------------------------------------------------------------- scenery
static uint16_t s_sky[GROUND_Y];
static uint8_t s_mtn[MAP_N], s_hill[MAP_N];
static uint16_t s_ground[SCR_H - GROUND_Y][64];
static uint8_t s_sun_hw[2 * SUN_R + 1], s_core_hw[2 * SUN_CORE + 1];
static uint8_t s_cloud[CLOUD_H][CLOUD_W];
static const struct { int16_t x, y; } CLOUDS[] = {{20, 26}, {150, 50}, {270, 18}};

static uint32_t rnd(void)
{
    g.rng ^= g.rng << 13;
    g.rng ^= g.rng >> 17;
    g.rng ^= g.rng << 5;
    return g.rng;
}

static uint8_t dino_idx(char c)
{
    switch (c) {
    case 'K': return 1;
    case 'G': return 2;
    case 'L': return 3;
    case 'W': return 4;
    case 'B': return 5;
    case 'O': return 6;
    case 'P': return 7;
    default:  return 0;
    }
}

static void build_dino(void)
{
    for (int f = 0; f < FR_COUNT; f++) {
        uint8_t *p = s_dino_px[f];
        for (int r = 0; r < DINO_H; r++) {
            const char *row = r < 14 ? DINO_BODY[r] : DINO_LEGS[f][r - 14];
            if (strlen(row) != DINO_W) ESP_LOGE(TAG, "dino row %d/%d has bad width", f, r);
            for (int c = 0; c < DINO_W; c++) p[r * DINO_W + c] = dino_idx(row[c]);
        }
        s_dino[f] = (sprite_t){DINO_W, DINO_H, p, DINO_PAL};
    }
    // Knocked-out frame: the eye becomes an X.
    static const uint8_t X[3][3] = {{5, 2, 5}, {2, 5, 2}, {5, 2, 5}};
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) s_dino_px[FR_DEAD][(2 + r) * DINO_W + 15 + c] = X[r][c];
}

static void outline(uint8_t *p, int w, int h)
{
    static uint8_t m[40 * 40];
    memcpy(m, p, (size_t)(w * h));
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (!m[y * w + x]) continue;
            bool edge = x == 0 || y == 0 || x == w - 1 || y == h - 1 || !m[y * w + x - 1] ||
                        !m[y * w + x + 1] || !m[(y - 1) * w + x] || !m[(y + 1) * w + x];
            if (edge) p[y * w + x] = 1;
        }
    }
}

static void make_rock(int t, int w, int h, float seed)
{
    uint8_t *p = s_ob_px[t];
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float dx = (x + 0.5f - w * 0.5f) / (w * 0.5f);
            float dy = (h - (y + 0.5f)) / h;
            float lim = 1.0f - 0.12f * fabsf(sinf(atan2f(dy, dx) * 3.0f + seed));
            if (dx * dx + dy * dy > lim * lim) {
                p[y * w + x] = 0;
                continue;
            }
            float l = -dx * 0.55f + dy * 0.8f;
            p[y * w + x] = l > 0.55f ? 3 : (l < 0.0f ? 4 : 2);
        }
    }
    outline(p, w, h);
    s_ob[t] = (sprite_t){(uint8_t)w, (uint8_t)h, p, ROCK_PAL};
}

static void make_crystal(int t, int w, int h)
{
    uint8_t *p = s_ob_px[t];
    float cx = w * 0.5f;
    for (int y = 0; y < h; y++) {
        float frac = (y + 1.0f) / (h * 0.45f);
        float half = frac >= 1.0f ? w * 0.5f : w * 0.5f * frac;
        for (int x = 0; x < w; x++) {
            float ax = x + 0.5f - cx;
            uint8_t v = 0;
            if (fabsf(ax) <= half) {
                v = ax < 0 ? 2 : 3;
                if (ax > -3.5f && ax < -2.0f && y > h * 0.25f && y < h * 0.85f) v = 4;
            }
            p[y * w + x] = v;
        }
    }
    outline(p, w, h);
    s_ob[t] = (sprite_t){(uint8_t)w, (uint8_t)h, p, CRYS_PAL};
}

static void make_log(int t, int w, int h)
{
    uint8_t *p = s_ob_px[t];
    const float r = 6.5f;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float qx = px < r ? r : (px > w - r ? w - r : px);
            float qy = py < r ? r : (py > h - r ? h - r : py);
            float ddx = px - qx, ddy = py - qy;
            uint8_t v = 0;
            if (ddx * ddx + ddy * ddy <= r * r) {
                float ex = (px - 6.0f) / 5.0f, ey = (py - h * 0.5f) / 7.5f, e = ex * ex + ey * ey;
                if (e <= 1.0f) v = (e > 0.30f && e < 0.48f) ? 4 : (e < 0.06f ? 5 : 3);   // cut end + ring
                else v = ((y == 4 || y == 11) && (x * 5) % 9 < 6) ? 5 : 2;              // bark
            }
            p[y * w + x] = v;
        }
    }
    outline(p, w, h);
    s_ob[t] = (sprite_t){(uint8_t)w, (uint8_t)h, p, LOG_PAL};
}

static uint16_t lerp_rgb(int r0, int g0, int b0, int r1, int g1, int b1, float t)
{
    int r = (int)(r0 + (r1 - r0) * t), gg = (int)(g0 + (g1 - g0) * t), b = (int)(b0 + (b1 - b0) * t);
    return RGB(r, gg, b);
}

static void build_world(void)
{
    for (int y = 0; y < GROUND_Y; y++) {
        s_sky[y] = y < 110 ? lerp_rgb(64, 104, 214, 150, 160, 236, y / 110.0f)
                           : lerp_rgb(150, 160, 236, 255, 196, 150, (y - 110) / (float)(GROUND_Y - 110));
    }
    for (int i = 0; i < MAP_N; i++) {
        float a = 6.2831853f * i / MAP_N;
        float m = 150 - 20 * sinf(3 * a + 0.3f) - 9 * sinf(7 * a + 1.1f) - 4 * sinf(17 * a + 2.0f);
        float h = 180 - 10 * sinf(2 * a + 0.8f) - 6 * sinf(5 * a + 2.4f) - 3 * sinf(11 * a);
        s_mtn[i] = (uint8_t)(m < 100 ? 100 : m > 190 ? 190 : m);
        s_hill[i] = (uint8_t)(h < 150 ? 150 : h > 200 ? 200 : h);
    }
    uint32_t keep = g.rng;
    g.rng = 0x1234567;
    for (int r = 0; r < SCR_H - GROUND_Y; r++) {
        for (int x = 0; x < 64; x++) {
            uint16_t c;
            if (r == 0) c = (rnd() % 5) ? RGB(118, 204, 84) : RGB(150, 224, 110);
            else if (r == 1) c = RGB(92, 180, 70);
            else if (r == 2) c = RGB(52, 120, 52);
            else {
                uint32_t k = rnd() % 100;
                c = k < 5 ? RGB(166, 118, 72) : k < 10 ? RGB(236, 206, 152) : RGB(214, 170, 110);
            }
            s_ground[r][x] = c;
        }
    }
    g.rng = keep;
    for (int i = 0; i <= 2 * SUN_R; i++) s_sun_hw[i] = (uint8_t)sqrtf((float)(SUN_R * SUN_R - (i - SUN_R) * (i - SUN_R)));
    for (int i = 0; i <= 2 * SUN_CORE; i++) s_core_hw[i] = (uint8_t)sqrtf((float)(SUN_CORE * SUN_CORE - (i - SUN_CORE) * (i - SUN_CORE)));
    static const struct { int x, y, r; } C[] = {{12, 11, 7}, {22, 8, 8}, {33, 11, 7}};
    for (int y = 0; y < CLOUD_H; y++) {
        for (int x = 0; x < CLOUD_W; x++) {
            bool in = (y >= 9 && y <= 15 && x >= 6 && x <= 38);
            for (int k = 0; k < 3 && !in; k++) {
                int dx = x - C[k].x, dy = y - C[k].y;
                in = dx * dx + dy * dy <= C[k].r * C[k].r;
            }
            s_cloud[y][x] = in ? (y >= 14 ? 2 : 1) : 0;
        }
    }
}

// ---------------------------------------------------------------- game logic
static int dino_top(void)
{
    return GROUND_Y + 2 - (DINO_H << DINO_SHIFT) - (g.y_q8 >> 8);
}

static int dino_frame(void)
{
    if (g.st == ST_DEAD) return FR_DEAD;
    if (g.air) return FR_JUMP;
    int period = 7 - (g.speed_q8 - SPEED0_Q8) / 300;
    if (period < 4) period = 4;
    return ((g.ticks / period) & 1) ? FR_RUN_B : FR_RUN_A;
}

static void save_u32(const char *key, uint32_t v)
{
    nvs_handle_t h;
    if (nvs_open("dino", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u32(h, key, v);
    nvs_commit(h);
    nvs_close(h);
}

static void add_obstacle(int type, int32_t x_px)
{
    for (int i = 0; i < MAX_OBS; i++) {
        if (!g.ob[i].on) {
            g.ob[i] = (obs_t){true, x_px << 8, (uint8_t)type};
            return;
        }
    }
}

static void spawn(void)
{
    int choice[5], n = 0;
    choice[n++] = OB_ROCK_S;
    choice[n++] = OB_LOG;
    if (g.score >= 150) {
        choice[n++] = OB_ROCK_L;
        choice[n++] = -1;                             // a pair of small rocks
    }
    if (g.score >= 400) choice[n++] = OB_CRYSTAL;
    int pick = choice[rnd() % n], width;
    if (pick < 0) {
        int w = s_ob[OB_ROCK_S].w;
        add_obstacle(OB_ROCK_S, SCR_W + 4);
        add_obstacle(OB_ROCK_S, SCR_W + 4 + w + 12);
        width = 2 * w + 12;
    } else {
        add_obstacle(pick, SCR_W + 4);
        width = s_ob[pick].w;
    }
    // Always leave room to land and take off again at the current speed.
    int32_t min_gap = g.speed_q8 * 44 + ((width + 30) << 8);
    g.spawn_q8 = min_gap + (int32_t)(rnd() % (uint32_t)(min_gap * 6 / 5));
}

static void spawn_dust(void)
{
    for (int i = 0, made = 0; i < MAX_DUST && made < 6; i++) {
        if (g.dust[i].life > 0) continue;
        g.dust[i] = (dust_t){
            .life = (int16_t)(12 + rnd() % 12),
            .x_q8 = (DINO_X + 12 + (int32_t)(rnd() % 22)) << 8,
            .y_q8 = (GROUND_Y - 2) << 8,
            .vx_q8 = -(int32_t)(rnd() % 400) - 80,
            .vy_q8 = -(int32_t)(rnd() % 300) - 120,
        };
        made++;
    }
}

static void tick_dust(void)
{
    for (int i = 0; i < MAX_DUST; i++) {
        dust_t *d = &g.dust[i];
        if (d->life <= 0) continue;
        d->life--;
        d->x_q8 += d->vx_q8;
        d->y_q8 += d->vy_q8;
        d->vy_q8 += 30;
    }
}

static void do_jump(void)
{
    g.air = true;
    g.vy_q8 = JUMP_V_Q8;
    g.y_q8 = 1;
    g.jump_buf = 0;
    sfx_play(SFX_JUMP);
}

static void start_run(void)
{
    memset(g.ob, 0, sizeof(g.ob));
    memset(g.dust, 0, sizeof(g.dust));
    g.run_q8 = 0;
    g.speed_q8 = SPEED0_Q8;
    g.y_q8 = g.vy_q8 = 0;
    g.air = false;
    g.jump_buf = 0;
    g.spawn_q8 = 240 << 8;
    g.score = g.hundreds = 0;
    g.hi_at_start = g.hi;
    g.announced = g.new_record = false;
    g.banner = 0;
    g.st = ST_RUN;
    sfx_play(SFX_START);
}

static bool hit(const obs_t *o, int frame)
{
    const sprite_t *ds = &s_dino[frame], *os = &s_ob[o->type];
    int dx0 = DINO_X, dy0 = dino_top();
    int ox0 = o->x_q8 >> 8, oy0 = GROUND_Y + 2 - os->h;
    int x0 = dx0 > ox0 ? dx0 : ox0, x1 = dx0 + (DINO_W << DINO_SHIFT);
    int y0 = dy0 > oy0 ? dy0 : oy0, y1 = dy0 + (DINO_H << DINO_SHIFT);
    if (ox0 + os->w < x1) x1 = ox0 + os->w;
    if (oy0 + os->h < y1) y1 = oy0 + os->h;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            // Obstacle outlines don't count, which makes near misses feel fair.
            if (ds->idx[((y - dy0) >> DINO_SHIFT) * DINO_W + ((x - dx0) >> DINO_SHIFT)] &&
                os->idx[(y - oy0) * os->w + (x - ox0)] >= 2)
                return true;
        }
    }
    return false;
}

static void die(void)
{
    g.st = ST_DEAD;
    g.dead_ticks = 0;
    sfx_play(SFX_DIE);
    if (g.score > g.hi) {
        g.hi = g.score;
        g.new_record = true;
        save_u32("hi", g.hi);
    }
    ESP_LOGI(TAG, "game over: score %lu, best %lu", (unsigned long)g.score, (unsigned long)g.hi);
}

static void tick_run(void)
{
    if (g.air) {
        g.y_q8 += g.vy_q8;
        g.vy_q8 -= GRAV_Q8;
        if (g.y_q8 <= 0) {
            g.y_q8 = g.vy_q8 = 0;
            g.air = false;
            spawn_dust();
            if (g.jump_buf > 0) do_jump();
            else sfx_play(SFX_LAND);
        }
    }
    if (g.jump_buf > 0) g.jump_buf--;

    int32_t extra = (int32_t)((g.run_q8 >> 8) / 34);
    g.speed_q8 = SPEED0_Q8 + (extra > SPEEDMAX_Q8 - SPEED0_Q8 ? SPEEDMAX_Q8 - SPEED0_Q8 : extra);
    g.dist_q8 += g.speed_q8;
    g.run_q8 += g.speed_q8;

    for (int i = 0; i < MAX_OBS; i++) {
        obs_t *o = &g.ob[i];
        if (!o->on) continue;
        o->x_q8 -= g.speed_q8;
        if ((o->x_q8 >> 8) + s_ob[o->type].w < -2) o->on = false;
    }
    g.spawn_q8 -= g.speed_q8;
    if (g.spawn_q8 <= 0) spawn();

    g.score = (g.run_q8 >> 8) / 10;
    if (g.hi_at_start > 0 && !g.announced && g.score > g.hi_at_start) {
        g.announced = true;
        g.banner = 2 * TICK_HZ;
        g.hundreds = g.score / 100;
        sfx_play(SFX_HIGH);
    } else if (g.score / 100 > g.hundreds) {
        g.hundreds = g.score / 100;
        sfx_play(SFX_SCORE);
    }

    int frame = dino_frame();
    for (int i = 0; i < MAX_OBS; i++) {
        if (g.ob[i].on && hit(&g.ob[i], frame)) {
            die();
            return;
        }
    }
}

void game_init(uint32_t hi, bool flip)
{
    memset(&g, 0, sizeof(g));
    g.hi = hi;
    g.flip = flip;
    g.rng = esp_random() | 1;
    build_dino();
    make_rock(OB_ROCK_S, 22, 18, 0.4f);
    make_rock(OB_ROCK_L, 28, 30, 1.9f);
    make_crystal(OB_CRYSTAL, 18, 36);
    make_log(OB_LOG, 40, 16);
    build_world();
    g.st = ST_TITLE;
    g.speed_q8 = SPEED0_Q8;
}

bool game_on_title(void)
{
    return g.st == ST_TITLE;
}

void game_input(const input_ev_t *e)
{
    bool voice = e->kind == IN_VOICE;
    bool press = voice || (e->kind == IN_BTN && e->ev == BSP_BTN_PRESS);
    bool click = voice || (e->kind == IN_BTN && e->ev == BSP_BTN_CLICK);
    bool hold = e->kind == IN_BTN && e->ev == BSP_BTN_LONG;

    switch (g.st) {
    case ST_TITLE:
        if (hold) {
            g.flip = !g.flip;
            gfx_set_flip(g.flip);
            save_u32("flip", g.flip);
        } else if (click) {
            start_run();
        }
        break;
    case ST_RUN:
        if (press) {
            if (!g.air) do_jump();
            else g.jump_buf = JUMP_BUFFER;
        }
        break;
    case ST_DEAD:
        if (click && g.dead_ticks >= DEAD_LOCK) start_run();
        break;
    }
}

void game_tick(void)
{
    g.ticks++;
    switch (g.st) {
    case ST_TITLE:
        g.dist_q8 += SPEED0_Q8;
        break;
    case ST_RUN:
        tick_run();
        break;
    case ST_DEAD:
        g.dead_ticks++;
        if (g.dead_ticks == 70 && g.new_record) sfx_play(SFX_HIGH);   // after the game-over tune
        break;
    }
    tick_dust();
    if (g.banner > 0) g.banner--;
    if (g.batt_banner > 0) g.batt_banner--;
}

void game_frame_begin(void)
{
    g.frame = dino_frame();
    snprintf(g.hud_score, sizeof(g.hud_score), "%05lu", (unsigned long)(g.score % 100000));
    snprintf(g.hud_hi, sizeof(g.hud_hi), "HI %05lu", (unsigned long)(g.hi % 100000));
    if (g.batt.level == BATT_FULL) snprintf(g.hud_batt, sizeof(g.hud_batt), "FULL");
    else snprintf(g.hud_batt, sizeof(g.hud_batt), "%d%%", g.batt.soc < 0 ? 0 : g.batt.soc > 100 ? 100 : g.batt.soc);
}

void game_battery(batt_state_t b)
{
    batt_level_t was = g.batt.level;
    g.batt = b;
    if (b.level == was) return;
    switch (b.level) {
    case BATT_LOW:                          // not when recovering from CRITICAL
        if (was != BATT_CRITICAL) {
            sfx_play(SFX_BATT_LOW);
            g.batt_banner = 3 * TICK_HZ;
        }
        break;
    case BATT_CRITICAL:
        sfx_play(SFX_BATT_CRIT);
        g.batt_banner = 3 * TICK_HZ;
        break;
    case BATT_FULL:                         // only when charging finishes, not at power-on
        if (was == BATT_CHARGING) {
            sfx_play(SFX_BATT_FULL);
            g.batt_banner = 3 * TICK_HZ;
        }
        break;
    default:
        g.batt_banner = 0;
        break;
    }
}

// ---------------------------------------------------------------- rendering
static void draw_sky(strip_t *s)
{
    for (int y = s->y0; y < s->y1 && y < GROUND_Y; y++) {
        uint16_t c = s_sky[y], *p = s->px + (y - s->y0) * SCR_W;
        for (int x = 0; x < SCR_W; x++) p[x] = c;
    }
}

static void draw_disc(strip_t *s, const uint8_t *hw, int r, uint16_t c)
{
    for (int i = 0; i <= 2 * r; i++) {
        int y = SUN_Y - r + i;
        if (y >= s->y0 && y < s->y1) gfx_fill_rect(s, SUN_X - hw[i], y, 2 * hw[i] + 1, 1, c);
    }
}

static void draw_clouds(strip_t *s)
{
    if (s->y0 > 80) return;
    const int span = SCR_W + CLOUD_W;
    int scroll = (int)((g.dist_q8 >> 8) >> 3);
    for (unsigned k = 0; k < sizeof(CLOUDS) / sizeof(CLOUDS[0]); k++) {
        int sx = ((CLOUDS[k].x - scroll) % span + span) % span - CLOUD_W / 2;
        for (int r = 0; r < CLOUD_H; r++) {
            int y = CLOUDS[k].y + r;
            if (y < s->y0 || y >= s->y1) continue;
            uint16_t *p = s->px + (y - s->y0) * SCR_W;
            for (int c = 0; c < CLOUD_W; c++) {
                int x = sx + c;
                if (x < 0 || x >= SCR_W || !s_cloud[r][c]) continue;
                p[x] = s_cloud[r][c] == 1 ? C_WHITE : RGB(226, 230, 250);
            }
        }
    }
}

static void draw_layer(strip_t *s, const uint8_t *map, uint32_t scroll, uint16_t c, uint16_t rim, int min_top)
{
    if (s->y1 <= min_top || s->y0 >= GROUND_Y) return;
    int ye = GROUND_Y < s->y1 ? GROUND_Y : s->y1;
    for (int x = 0; x < SCR_W; x++) {
        int top = map[(x + scroll) & (MAP_N - 1)];
        int y = top > s->y0 ? top : s->y0;
        uint16_t *p = s->px + (y - s->y0) * SCR_W + x;
        for (; y < ye; y++, p += SCR_W) *p = y < top + 2 ? rim : c;
    }
}

static void draw_ground(strip_t *s)
{
    uint32_t off = (g.dist_q8 >> 8) & 63;
    for (int y = s->y0 > GROUND_Y ? s->y0 : GROUND_Y; y < s->y1; y++) {
        const uint16_t *t = s_ground[y - GROUND_Y];
        uint16_t *p = s->px + (y - s->y0) * SCR_W;
        for (int x = 0; x < SCR_W; x++) p[x] = t[(x + off) & 63];
    }
}

static void text_c(strip_t *s, const char *t, int y, int scale, uint16_t c)
{
    gfx_text_shadow(s, t, (SCR_W - gfx_text_w(t, scale)) / 2, y, scale, c, C_SHADOW);
}

// Battery icon in the top-left corner: 20x11 body + nub, fill by percent, then
// a charge bolt (computer connected) and the percentage. Rows 10..22.
static const uint8_t BOLT[7] = {0x02, 0x04, 0x08, 0x1F, 0x02, 0x04, 0x08};

static void draw_battery(strip_t *s)
{
    const batt_state_t *b = &g.batt;
    if (b->level == BATT_UNKNOWN || s->y0 > 22) return;
    const int x = 10, y = 10;
    bool low = b->level == BATT_LOW || b->level == BATT_CRITICAL;
    bool usb = b->level == BATT_CHARGING || b->level == BATT_FULL;
    uint16_t txt = low ? C_BATT_LOW : C_PALE;

    gfx_fill_rect(s, x + 1, y + 1, 20, 11, C_SHADOW);          // drop shadow
    gfx_fill_rect(s, x, y, 20, 11, C_WHITE);                   // body outline
    gfx_fill_rect(s, x + 20, y + 3, 2, 5, C_WHITE);            // nub
    gfx_fill_rect(s, x + 1, y + 1, 18, 9, C_SHADOW);           // empty interior

    int w = (b->soc * 16 + 50) / 100;
    if (b->soc > 0 && w < 1) w = 1;
    if (b->level == BATT_FULL) w = 16;
    if (b->level == BATT_CHARGING && w < 16) w += (int)(g.ticks / 12) % (17 - w);   // filling animation
    uint16_t fill = b->soc <= BATT_LOW_ON ? C_BATT_LOW : b->soc <= 40 ? C_GOLD : C_BATT_OK;
    if (usb) fill = C_BATT_OK;
    int blink = b->level == BATT_CRITICAL ? 10 : 20;
    if (!low || (g.ticks / blink) % 2 == 0) gfx_fill_rect(s, x + 2, y + 2, w, 7, fill);

    int tx = x + 26;
    if (usb) {
        for (int r = 0; r < 7; r++) {
            for (int c = 0; c < 5; c++) {
                if (BOLT[r] & (0x10 >> c)) {
                    gfx_fill_rect(s, tx + c + 1, y + 2 + r + 1, 1, 1, C_SHADOW);
                    gfx_fill_rect(s, tx + c, y + 2 + r, 1, 1, C_GOLD);
                }
            }
        }
        tx += 9;
    }
    gfx_text_shadow(s, g.hud_batt, tx, y + 2, 1, b->level == BATT_FULL ? C_BATT_OK : txt, C_SHADOW);
}

// Title and game-over screens: a two-line message right of the dino (x >= 89 clears it).
static void draw_batt_alert(strip_t *s)
{
    switch (g.batt.level) {
    case BATT_LOW:
        text_c(s, "LOW BATTERY", 164, 2, C_GOLD);
        text_c(s, "PLEASE CHARGE SOON", 184, 1, C_PALE);
        break;
    case BATT_CRITICAL:
        if ((g.ticks / 15) % 2 == 0) text_c(s, "CHARGE NOW!", 164, 2, C_BATT_LOW);
        text_c(s, "BATTERY ALMOST EMPTY", 184, 1, C_PALE);
        break;
    case BATT_FULL:
        text_c(s, "BATTERY FULL", 164, 2, C_BATT_OK);
        text_c(s, "YOU CAN UNPLUG", 184, 1, C_PALE);
        break;
    default:
        break;
    }
}

static void draw_hud(strip_t *s)
{
    draw_battery(s);
    if (g.st == ST_TITLE) {
        text_c(s, "DINO HOP", 34, 4, C_TITLE);
        text_c(s, "PRESS ANY BUTTON", 90, 2, C_WHITE);
        text_c(s, "OR SAY JUMP!", 112, 2, C_WHITE);
        if (g.hi) text_c(s, g.hud_hi, 140, 2, C_PALE);
        gfx_text(s, "HOLD ANY BUTTON: FLIP SCREEN", 20, 226, 1, C_DIRT_TXT);
        gfx_text(s, "MIC", 214, 226, 1, C_DIRT_TXT);
        int lvl = sfx_mic_level();
        if (lvl > 150) lvl = 150;
        gfx_fill_rect(s, 236, 226, 64, 7, RGB(110, 70, 36));
        gfx_fill_rect(s, 236, 226, lvl * 64 / 150, 7, lvl >= 100 ? C_GOLD : RGB(120, 220, 110));
        gfx_fill_rect(s, 236 + 64 * 100 / 150, 225, 1, 9, C_WHITE);   // trigger threshold
        draw_batt_alert(s);
        return;
    }
    int score_x = SCR_W - 14 - gfx_text_w(g.hud_score, 2);
    gfx_text_shadow(s, g.hud_hi, score_x - 16 - gfx_text_w(g.hud_hi, 2), 12, 2, C_PALE, C_SHADOW);
    gfx_text_shadow(s, g.hud_score, score_x, 12, 2, C_WHITE, C_SHADOW);
    if (g.st == ST_RUN && g.banner > 0 && (g.banner / 8) % 2 == 0) text_c(s, "NEW RECORD!", 52, 2, C_GOLD);
    if (g.st == ST_RUN && g.batt_banner > 0 && (g.batt_banner / 8) % 2 == 0) {
        const char *msg = g.batt.level == BATT_FULL ? "BATTERY FULL"
                        : g.batt.level == BATT_CRITICAL ? "CHARGE NOW!" : "LOW BATTERY";
        text_c(s, msg, 34, 2, g.batt.level == BATT_FULL ? C_BATT_OK : C_BATT_LOW);
    }
    if (g.st == ST_DEAD) {
        text_c(s, "GAME OVER", 62, 3, C_WHITE);
        if (g.new_record) text_c(s, "NEW HIGH SCORE!", 98, 2, C_GOLD);
        if (g.dead_ticks >= DEAD_LOCK && (g.dead_ticks / 20) % 2 == 0) text_c(s, "PRESS TO RETRY", 124, 2, C_WHITE);
        draw_batt_alert(s);
    }
}

void game_render(strip_t *s, void *ctx)
{
    uint32_t d = g.dist_q8 >> 8;
    draw_sky(s);
    if (s->y0 < SUN_Y + SUN_R + 1 && s->y1 > SUN_Y - SUN_R) {
        draw_disc(s, s_sun_hw, SUN_R, C_SUN);
        draw_disc(s, s_core_hw, SUN_CORE, C_SUN_CORE);
    }
    draw_clouds(s);
    draw_layer(s, s_mtn, d >> 2, C_MTN, C_MTN_TOP, 100);
    draw_layer(s, s_hill, d >> 1, C_HILL, C_HILL_TOP, 150);
    draw_ground(s);
    for (int i = 0; i < MAX_OBS; i++) {
        const obs_t *o = &g.ob[i];
        if (o->on) gfx_sprite(s, &s_ob[o->type], o->x_q8 >> 8, GROUND_Y + 2 - s_ob[o->type].h, 0);
    }
    for (int i = 0; i < MAX_DUST; i++) {
        const dust_t *dd = &g.dust[i];
        if (dd->life > 0) gfx_fill_rect(s, dd->x_q8 >> 8, dd->y_q8 >> 8, 3, 3, C_DUST);
    }
    gfx_sprite(s, &s_dino[g.frame], DINO_X, dino_top(), DINO_SHIFT);
    draw_hud(s);
}
