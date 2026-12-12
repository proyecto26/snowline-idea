// SPDX-License-Identifier: MIT
/* Snowline rules: the slope scrolls up past a skier held in the upper part
 * of the screen. Trees end the run, ramps launch big jumps, and passing between
 * the two flags of a gate scores. Pure C, no rendering. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "include/app_game.h"

/* Layout, in pixels. */
#define SKIER_Y              200.0f  /* Low enough to read the skier, clear of the HUD and JUMP. */
#define SKIER_MIN_X          16.0f
#define SPAWN_MARGIN_Y       24.0f   /* New objects start below the bottom edge. */
#define GATE_EDGE_MARGIN     16.0f
#define GATE_CLEAR_Y         56.0f   /* Trees this close to a new gate are removed. */
#define DESPAWN_Y            (-40.0f)

/* Motion, in pixels per second. */
#define START_SCROLL         160.0f
#define MAX_SCROLL           300.0f
#define SCROLL_STEP          3.0f    /* Added after every gate. */
#define STEER_GAIN           3.0f    /* Lateral speed per pixel of distance, 1/s. */
#define SKIER_MAX_SPEED      360.0f
#define LEAN_SPEED           20.0f   /* Slower than this skis straight. */

/* Tilt steering: accelerometer offset from the neutral grip, in g. Sensor X is
 * mirrored relative to the screen on the ESP-Mosaico. */
#define TILT_SIGN_X          (-1.0f)
#define TILT_DEADZONE_G      0.05f
#define TILT_FULL_G          0.35f   /* About 20 degrees reaches full speed. */
#define TILT_RESPONSE        8.0f    /* Velocity tracking rate, 1/s. */
#define PAD_DEADZONE         0.05f   /* The joystick applies its own; this trims noise. */

/* Spawning, in milliseconds. */
#define SPAWN_MIN_MS         250
#define SPAWN_MAX_MS         330
#define SPAWN_FLOOR_MS       90
#define SPAWN_STEP_MS        6
#define GATE_EVERY           20      /* Objects between gates. */
#define SPAWN_ROLL           48U     /* Each slot rolls 0..47 to pick what appears. */
#define TREE_ROLLS           32U     /* Two thirds of the slots are pines. */
#define RAMP_ROLLS           3U      /* One ramp in 16 slots; the rest is open snow. */
#define GATE_PAUSE_MS        500     /* Extra gap after a gate. */

/* Hit boxes, half extents around each anchor. */
#define SKIER_HALF_W         6.0f
#define SKIER_HALF_H         5.0f
#define TREE_HALF_W          5.0f
#define TREE_HALF_H          4.0f
#define GATE_INSET           4.0f    /* Passing must clear the poles by this much. */
#define RAMP_HALF_W          20.0f   /* The skier's feet must cross the lip within this. */
#define GATE_CLEAR_X         24.0f   /* Objects this close to a new gate's span are removed. */

#define GATE_POINTS          10U
#define CRASH_MS             3000
#define CRASH_BRAKE_MS       600     /* The slope slows to a stop over this time. */
#define SKIS_SPIN_DEG_S      540.0f
#define POPUP_LIFETIME_S     0.8f

/* Jumps: airborne time, arc height, the pine bonus and its speed boost. */
#define JUMP_TICKS           18      /* 0.6 s at 30 Hz. */
#define JUMP_HEIGHT          22.0f
#define PINE_POINTS          5U
#define PINE_CLEAR_X         16.0f   /* Pine counts as jumped within this many px. */
#define BOOST_TICKS          60      /* 2 s; a new pine refreshes it, never stacks. */
#define BOOST_FACTOR         1.4f
#define SHOWER_FLAKES        12
#define SHOWER_LIFETIME_S    0.7f

/* Ramp jumps and the 360 spin. */
#define RAMP_JUMP_TICKS      36      /* 1.2 s at 30 Hz. */
#define RAMP_JUMP_HEIGHT     48.0f
#define SPIN_TICKS           18      /* 0.6 s for a full turn. */
#define SPIN_POINTS          25U

struct app_game {
    app_game_config_t config;
    app_game_world_t world;
    float dt;
    float skier_vx;
    float target_x;
    float skis_vx;
    struct {
        bool down;
        bool latched;            /* Started on a button or carried across screens: never steers. */
        int32_t id, x;
    } touch[APP_GAME_MAX_TOUCHES];
    uint8_t jump_ticks;
    uint8_t jump_total;          /* Length of the current jump, ticks. */
    float jump_peak;             /* Height of the current jump, px. */
    uint8_t spin_ticks;
    uint8_t boost_ticks;
    uint32_t rng;
    int32_t spawn_timer_ms;
    int32_t spawn_min_ms, spawn_max_ms;
    uint32_t spawn_count;
    int32_t crash_ms;
    float tilt_x, tilt_y;        /* Latest sample, g. */
    float tilt_zero_x;
    float pad_x;
    bool pad_a, pad_start;       /* Held in the last connected sample, for press edges. */
    bool pad_linked;             /* The previous sample was connected. */
};

static uint32_t rng_next(app_game_handle_t g)
{
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int32_t rng_between(app_game_handle_t g, int32_t lo, int32_t hi)
{
    return lo + (int32_t)(rng_next(g) % (uint32_t)(hi - lo + 1));
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Fingers already down when the screen changes must not act on the new one. */
static void latch_all(app_game_handle_t g)
{
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        g->touch[i].latched = g->touch[i].down;
    }
}

static app_game_item_t *free_item(app_game_handle_t g)
{
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        if (!g->world.items[i].alive) {
            return &g->world.items[i];
        }
    }
    return NULL;
}

static void place_item(app_game_item_t *item, app_game_item_kind_t kind, float x, float y)
{
    item->alive = true;
    item->passed = false;
    item->kind = kind;
    item->pos.x = x;
    item->pos.y = y;
}

/* A gate keeps its opening fair: nearby objects inside its span are removed. */
static void spawn_gate(app_game_handle_t g, float y)
{
    const float max_x = (float)g->config.width - GATE_EDGE_MARGIN - (float)APP_GAME_GATE_WIDTH;
    const float x = (float)rng_between(g, (int32_t)GATE_EDGE_MARGIN, (int32_t)max_x);
    app_game_item_t *gate = free_item(g);
    if (!gate) {
        return;
    }
    place_item(gate, APP_GAME_ITEM_GATE, x, y);
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        app_game_item_t *other = &g->world.items[i];
        if (other->alive && other->kind != APP_GAME_ITEM_GATE &&
                fabsf(other->pos.y - y) < GATE_CLEAR_Y &&
                other->pos.x > x - GATE_CLEAR_X &&
                other->pos.x < x + (float)APP_GAME_GATE_WIDTH + GATE_CLEAR_X) {
            other->alive = false;
        }
    }
}

static void spawn_next(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const float y = (float)g->config.height + SPAWN_MARGIN_Y;
    if (++g->spawn_count % GATE_EVERY == 0) {
        spawn_gate(g, y);
        w->scroll_speed = fminf(MAX_SCROLL, w->scroll_speed + SCROLL_STEP);
        if (g->spawn_min_ms > SPAWN_FLOOR_MS) {
            g->spawn_min_ms -= SPAWN_STEP_MS;
            g->spawn_max_ms -= SPAWN_STEP_MS;
        }
        g->spawn_timer_ms = GATE_PAUSE_MS;
        return;
    }
    const uint32_t roll = rng_next(g) % SPAWN_ROLL;
    const float x = (float)rng_between(g, -10, (int32_t)g->config.width + 10);
    app_game_item_t *item = free_item(g);
    if (item && roll < TREE_ROLLS) {
        place_item(item, APP_GAME_ITEM_TREE, x, y);
    } else if (item && roll < TREE_ROLLS + RAMP_ROLLS) {
        /* Ramps stay fully on screen so their lip can be reached. */
        place_item(item, APP_GAME_ITEM_RAMP, clampf(x, 40.0f, (float)g->config.width - 40.0f), y);
    }
    g->spawn_timer_ms = rng_between(g, g->spawn_min_ms, g->spawn_max_ms);
}

static void start_run(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    memset(w->items, 0, sizeof(w->items));
    w->phase = APP_GAME_PHASE_PLAY;
    w->score = 0;
    w->gates = 0;
    w->lean = 0;
    w->trail_count = 0;
    w->popup_life = 0.0f;
    w->scroll_speed = START_SCROLL;
    w->skier.x = (float)g->config.width * 0.5f;
    w->skier.y = SKIER_Y;
    g->target_x = w->skier.x;
    g->skier_vx = 0.0f;
    g->spawn_min_ms = SPAWN_MIN_MS;
    g->spawn_max_ms = SPAWN_MAX_MS;
    g->spawn_count = 0;
    g->spawn_timer_ms = SPAWN_MAX_MS;
    g->tilt_zero_x = g->tilt_x;   /* Calibrate: however it is held now is level. */
    g->jump_ticks = 0;
    g->jump_total = 0;
    g->spin_ticks = 0;
    g->boost_ticks = 0;
    w->airborne = false;
    w->boosting = false;
    w->ramp_air = false;
    w->spinning = false;
    w->spin_angle = 0.0f;
    w->spins = 0;
    w->jump_height = 0.0f;
    memset(w->shower, 0, sizeof(w->shower));
}

static float tilt_axis(float offset_g)
{
    const float magnitude = fabsf(offset_g);
    if (magnitude < TILT_DEADZONE_G) {
        return 0.0f;
    }
    const float scaled = clampf((magnitude - TILT_DEADZONE_G) / (TILT_FULL_G - TILT_DEADZONE_G), 0.0f, 1.0f);
    return offset_g < 0.0f ? -scaled : scaled;
}

static void steer_skier(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    int steer = -1;
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        if (g->touch[i].down && !g->touch[i].latched) {
            steer = i;
            break;
        }
    }
    const bool touching = steer >= 0;
    const bool pad = w->pad_enabled && w->pad_status == APP_GAME_PAD_CONNECTED;
    if (touching) {
        g->target_x = (float)g->touch[steer].x;
    }
    if (!touching && pad) {
        /* Joystick: the stick sets a target speed, like tilt. */
        const float x = fabsf(g->pad_x) < PAD_DEADZONE ? 0.0f : clampf(g->pad_x, -1.0f, 1.0f);
        g->skier_vx += (SKIER_MAX_SPEED * x - g->skier_vx) * TILT_RESPONSE * g->dt;
        g->target_x = w->skier.x;
    } else if (!touching && w->tilt_enabled) {
        /* Tilt sets a target speed; the skier eases toward it. */
        const float wanted = SKIER_MAX_SPEED * tilt_axis(TILT_SIGN_X * (g->tilt_x - g->tilt_zero_x));
        g->skier_vx += (wanted - g->skier_vx) * TILT_RESPONSE * g->dt;
        g->target_x = w->skier.x;
    } else {
        g->skier_vx = clampf(STEER_GAIN * (g->target_x - w->skier.x), -SKIER_MAX_SPEED, SKIER_MAX_SPEED);
    }
    w->skier.x = clampf(w->skier.x + g->skier_vx * g->dt, SKIER_MIN_X, (float)g->config.width - SKIER_MIN_X);
    w->lean = g->skier_vx < -LEAN_SPEED ? -1 : (g->skier_vx > LEAN_SPEED ? 1 : 0);
}

static void push_trail(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (w->trail_count == APP_GAME_TRAIL) {
        memmove(&w->trail[0], &w->trail[1], sizeof(w->trail[0]) * (APP_GAME_TRAIL - 1));
        --w->trail_count;
    }
    w->trail[w->trail_count++] = w->skier;
}

static void scroll_trail(app_game_handle_t g, float dy)
{
    for (int i = 0; i < g->world.trail_count; ++i) {
        g->world.trail[i].y -= dy;
    }
}

static bool hits_tree(const app_game_world_t *w, const app_game_item_t *tree)
{
    return fabsf(tree->pos.x - w->skier.x) < TREE_HALF_W + SKIER_HALF_W &&
           fabsf(tree->pos.y - w->skier.y) < TREE_HALF_H + SKIER_HALF_H;
}

static void crash(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    w->phase = APP_GAME_PHASE_CRASH;
    w->skis = w->skier;
    w->skis_angle = 0.0f;
    g->skis_vx = g->skier_vx * 1.5f;
    g->crash_ms = CRASH_MS;
    if (w->score > w->best) {
        w->best = w->score;
    }
}

static void show_popup(app_game_handle_t g, float x, float y, uint8_t points, const char *text)
{
    app_game_world_t *w = &g->world;
    w->popup.x = x;
    w->popup.y = y;
    w->popup_life = 1.0f;
    w->popup_points = points;
    snprintf(w->popup_text, sizeof(w->popup_text), "%s", text);
}

/* A gate scores when its flags cross the skier's line with the skier between them. */
static void check_gate(app_game_handle_t g, app_game_item_t *gate, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (gate->passed || previous_y < w->skier.y || gate->pos.y >= w->skier.y) {
        return;
    }
    gate->passed = true;
    const float left = gate->pos.x + GATE_INSET;
    const float right = gate->pos.x + (float)APP_GAME_GATE_WIDTH - GATE_INSET;
    if (w->skier.x > left && w->skier.x < right) {
        w->score += GATE_POINTS;
        ++w->gates;
        show_popup(g, gate->pos.x + (float)APP_GAME_GATE_WIDTH * 0.5f, w->skier.y - 24.0f,
                   (uint8_t)GATE_POINTS, "+10");
    }
}

static void emit_shower(app_game_handle_t g, float x, float y)
{
    int left = SHOWER_FLAKES;
    for (int i = 0; i < APP_GAME_MAX_SHOWER && left > 0; ++i) {
        app_game_flake_t *f = &g->world.shower[i];
        if (f->life <= 0.0f) {
            f->pos.x = x + (float)rng_between(g, -12, 12);
            f->pos.y = y - (float)rng_between(g, 10, 34);
            f->vy = (float)rng_between(g, 20, 70);
            f->life = 1.0f;
            --left;
        }
    }
}

/* A pine that passes under the airborne skier counts once: points, a snow
 * shower from its branches and a short speed boost (refreshed, not stacked). */
static void clear_pine(app_game_handle_t g, app_game_item_t *tree, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (tree->passed || previous_y < w->skier.y || tree->pos.y >= w->skier.y ||
            fabsf(tree->pos.x - w->skier.x) > PINE_CLEAR_X) {
        return;
    }
    tree->passed = true;
    w->score += PINE_POINTS;
    g->boost_ticks = BOOST_TICKS;
    w->boosting = true;
    show_popup(g, tree->pos.x, w->skier.y - 30.0f, (uint8_t)PINE_POINTS, "+5");
    emit_shower(g, tree->pos.x, tree->pos.y);
}

static void launch(app_game_handle_t g, uint8_t ticks, float peak)
{
    g->jump_ticks = ticks;
    g->jump_total = ticks;
    g->jump_peak = peak;
    g->world.airborne = true;
}

/* A spin that finishes on the landing tick still counts; one still turning
 * when the skis touch down is a crash. */
static void update_jump(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (g->spin_ticks > 0) {
        --g->spin_ticks;
        w->spin_angle = 360.0f * (1.0f - (float)g->spin_ticks / (float)SPIN_TICKS);
        if (g->spin_ticks == 0) {
            w->spinning = false;
            w->spin_angle = 0.0f;
            w->score += SPIN_POINTS;
            ++w->spins;
            show_popup(g, w->skier.x, w->skier.y - 70.0f, (uint8_t)SPIN_POINTS, "360!");
        }
    }
    if (g->jump_ticks > 0) {
        --g->jump_ticks;
        const float t = 1.0f - (float)g->jump_ticks / (float)g->jump_total;
        w->jump_height = g->jump_peak * sinf(3.14159265f * t);
        w->airborne = g->jump_ticks > 0;
        if (!w->airborne) {
            w->jump_height = 0.0f;
            w->ramp_air = false;
            if (w->spinning) {
                g->spin_ticks = 0;
                w->spinning = false;
                crash(g);
            }
        }
    }
    if (g->boost_ticks > 0 && --g->boost_ticks == 0) {
        w->boosting = false;
    }
    for (int i = 0; i < APP_GAME_MAX_SHOWER; ++i) {
        app_game_flake_t *f = &w->shower[i];
        if (f->life > 0.0f) {
            f->pos.y += f->vy * g->dt;
            f->life -= g->dt / SHOWER_LIFETIME_S;
        }
    }
}

static void update_items(app_game_handle_t g, float dy)
{
    app_game_world_t *w = &g->world;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        app_game_item_t *item = &w->items[i];
        if (!item->alive) {
            continue;
        }
        const float previous_y = item->pos.y;
        item->pos.y -= dy;
        if (item->pos.y < DESPAWN_Y) {
            item->alive = false;
            continue;
        }
        if (w->phase != APP_GAME_PHASE_PLAY) {
            continue;
        }
        if (item->kind == APP_GAME_ITEM_GATE) {
            check_gate(g, item, previous_y);
        } else if (item->kind == APP_GAME_ITEM_RAMP) {
            /* The lip crossing the skier's line on the ground launches once. */
            if (!w->airborne && !item->passed && previous_y >= w->skier.y && item->pos.y < w->skier.y &&
                    fabsf(item->pos.x - w->skier.x) < RAMP_HALF_W) {
                item->passed = true;
                launch(g, RAMP_JUMP_TICKS, RAMP_JUMP_HEIGHT);
                w->ramp_air = true;
            }
        } else if (item->kind == APP_GAME_ITEM_TREE) {
            if (w->airborne) {
                clear_pine(g, item, previous_y);   /* Sailing over: no collision. */
            } else if (hits_tree(w, item)) {
                crash(g);                          /* Includes landing on a pine. */
            }
        }
    }
}

static void update_crash(app_game_handle_t g, int32_t step_ms, float dy)
{
    app_game_world_t *w = &g->world;
    w->skier.y -= dy;                     /* The fallen skier stays on the slope. */
    w->skis.x += g->skis_vx * g->dt;
    w->skis.y -= dy * 0.5f;
    w->skis_angle += SKIS_SPIN_DEG_S * g->dt;
    g->crash_ms -= step_ms;
    if (g->crash_ms <= 0) {
        w->phase = APP_GAME_PHASE_OVER;
        latch_all(g);
    }
}

app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *ret_handle)
{
    if (!ret_handle) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    *ret_handle = NULL;
    if (!config || !config->width || !config->height || !config->tick_hz || config->tick_hz > 240) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    app_game_handle_t game = calloc(1, sizeof(*game));
    if (!game) {
        return APP_GAME_NO_MEMORY;
    }
    game->config = *config;
    game->dt = 1.0f / (float)config->tick_hz;
    game->world.tilt_enabled = true;
    app_game_reset(game);
    *ret_handle = game;
    return APP_GAME_OK;
}

void app_game_destroy(app_game_handle_t *handle)
{
    if (handle) {
        free(*handle);
        *handle = NULL;
    }
}

void app_game_reset(app_game_handle_t game)
{
    if (!game) {
        return;
    }
    app_game_world_t *w = &game->world;
    const uint32_t best = w->best;
    const bool tilt = w->tilt_enabled, pad = w->pad_enabled;
    const app_game_pad_status_t pad_status = w->pad_status;
    memset(w, 0, sizeof(*w));
    w->tilt_enabled = tilt;
    w->pad_enabled = pad;
    w->pad_status = pad_status;
    w->phase = APP_GAME_PHASE_MENU;
    w->best = best;
    w->scroll_speed = START_SCROLL;
    w->skier.x = (float)game->config.width * 0.5f;
    w->skier.y = SKIER_Y;
    game->rng = game->config.seed ? game->config.seed : 0x2545F491U;
    latch_all(game);
}

void app_game_set_paused(app_game_handle_t game, bool paused)
{
    if (game) {
        game->world.paused = paused;
    }
}

static bool inside(int32_t x, int32_t y, int32_t bx, int32_t by, int32_t bw, int32_t bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* Pause menu: Resume re-levels tilt to the current grip, Tilt toggles steering,
 * Quit returns to the title. Every press here is latched so it never steers. */
static void handle_pause_menu(app_game_handle_t game, int32_t x, int32_t y)
{
    const int32_t bx = APP_GAME_MENU_BUTTON_X, bw = APP_GAME_MENU_BUTTON_W, bh = APP_GAME_MENU_BUTTON_H;
    if (inside(x, y, bx, APP_GAME_MENU_RESUME_Y, bw, bh)) {
        game->tilt_zero_x = game->tilt_x;
        game->world.paused = false;
    } else if (inside(x, y, bx, APP_GAME_MENU_TILT_Y, bw, bh)) {
        game->world.tilt_enabled = !game->world.tilt_enabled;
    } else if (inside(x, y, bx, APP_GAME_MENU_PAD_Y, bw, bh)) {
        app_game_set_pad_enabled(game, !game->world.pad_enabled);
    } else if (inside(x, y, bx, APP_GAME_MENU_QUIT_Y, bw, bh)) {
        if (game->world.score > game->world.best) {
            game->world.best = game->world.score;
        }
        app_game_reset(game);
    }
}

static bool on_jump_button(int32_t x, int32_t y)
{
    const int32_t dx = x - APP_GAME_JUMP_BUTTON_X, dy = y - APP_GAME_JUMP_BUTTON_Y;
    return dx * dx + dy * dy <= APP_GAME_JUMP_BUTTON_R * APP_GAME_JUMP_BUTTON_R;
}

/* A new press: returns true when it hit a button (the finger must not steer). */
static bool handle_press(app_game_handle_t game, int32_t x, int32_t y)
{
    app_game_world_t *w = &game->world;
    if (w->paused) {
        handle_pause_menu(game, x, y);
        return true;
    }
    if (w->phase == APP_GAME_PHASE_MENU || w->phase == APP_GAME_PHASE_OVER) {
        if (inside(x, y, APP_GAME_TILT_BUTTON_X, APP_GAME_TILT_BUTTON_Y,
                   APP_GAME_TILT_BUTTON_W, APP_GAME_TILT_BUTTON_H)) {
            w->tilt_enabled = !w->tilt_enabled;
        } else if (inside(x, y, APP_GAME_PAD_BUTTON_X, APP_GAME_TILT_BUTTON_Y,
                          APP_GAME_TILT_BUTTON_W, APP_GAME_TILT_BUTTON_H)) {
            app_game_set_pad_enabled(game, !w->pad_enabled);
        } else {
            start_run(game);
            return false;                /* The starting finger may steer right away. */
        }
        return true;
    }
    if (inside(x, y, APP_GAME_PAUSE_BUTTON_X, APP_GAME_PAUSE_BUTTON_Y,
               APP_GAME_PAUSE_BUTTON_W, APP_GAME_PAUSE_BUTTON_H)) {
        w->paused = true;
        return true;
    }
    if (w->phase == APP_GAME_PHASE_PLAY && on_jump_button(x, y)) {
        app_game_jump(game);
        return true;
    }
    return false;
}

void app_game_set_touch(app_game_handle_t game, int32_t track, int32_t x, int32_t y, bool pressed)
{
    if (!game) {
        return;
    }
    const int32_t max_x = game->config.width - 1, max_y = game->config.height - 1;
    x = x < 0 ? 0 : (x > max_x ? max_x : x);
    y = y < 0 ? 0 : (y > max_y ? max_y : y);
    int slot = -1;
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        if (game->touch[i].down && game->touch[i].id == track) {
            slot = i;
        }
    }
    for (int i = 0; slot < 0 && pressed && i < APP_GAME_MAX_TOUCHES; ++i) {
        if (!game->touch[i].down) {
            slot = i;                    /* A new finger takes a free slot. */
            game->touch[i].latched = false;
        }
    }
    if (slot < 0) {
        return;                          /* Release of an unknown finger, or a third one. */
    }
    const bool new_press = pressed && !game->touch[slot].down;
    game->touch[slot].id = track;
    game->touch[slot].x = x;
    game->touch[slot].down = pressed;
    if (!pressed) {
        game->touch[slot].latched = false;
        return;
    }
    if (new_press && handle_press(game, x, y)) {
        game->touch[slot].latched = true;
    }
}

void app_game_set_pointer(app_game_handle_t game, int32_t x, int32_t y, bool pressed)
{
    app_game_set_touch(game, 0, x, y, pressed);
}

void app_game_jump(app_game_handle_t game)
{
    if (!game || game->world.paused || game->world.phase != APP_GAME_PHASE_PLAY) {
        return;
    }
    app_game_world_t *w = &game->world;
    if (game->jump_ticks == 0) {
        launch(game, JUMP_TICKS, JUMP_HEIGHT);
    } else if (w->ramp_air && game->spin_ticks == 0) {
        game->spin_ticks = SPIN_TICKS;
        w->spinning = true;
        w->spin_angle = 0.0f;
    }
}

void app_game_set_tilt(app_game_handle_t game, float x_g, float y_g)
{
    if (game) {
        game->tilt_x = x_g;
        game->tilt_y = y_g;
    }
}

void app_game_set_tilt_enabled(app_game_handle_t game, bool enabled)
{
    if (game) {
        game->world.tilt_enabled = enabled;
    }
}

void app_game_set_pad_enabled(app_game_handle_t game, bool enabled)
{
    if (!game) {
        return;
    }
    game->world.pad_enabled = enabled;
    if (!enabled) {
        game->world.pad_status = APP_GAME_PAD_OFF;
        game->pad_x = 0.0f;
        game->pad_a = game->pad_start = game->pad_linked = false;
    }
}

/* A: start a run from the title or game-over card, or resume from pause.
 * START: pause or resume while a run is on screen. Buttons act on press. */
static void pad_buttons(app_game_handle_t game, bool a_pressed, bool start_pressed)
{
    app_game_world_t *w = &game->world;
    const bool in_run = w->phase == APP_GAME_PHASE_PLAY || w->phase == APP_GAME_PHASE_CRASH;
    if (w->paused && (a_pressed || start_pressed)) {
        game->tilt_zero_x = game->tilt_x;
        w->paused = false;
    } else if (start_pressed && in_run) {
        w->paused = true;
    } else if (a_pressed && (w->phase == APP_GAME_PHASE_MENU || w->phase == APP_GAME_PHASE_OVER)) {
        start_run(game);
    } else if (a_pressed && w->phase == APP_GAME_PHASE_PLAY) {
        app_game_jump(game);
    }
}

void app_game_set_pad(app_game_handle_t game, const app_game_pad_t *pad)
{
    if (!game || !pad || !game->world.pad_enabled) {
        return;
    }
    game->world.pad_status = pad->status;
    const bool connected = pad->status == APP_GAME_PAD_CONNECTED;
    game->pad_x = connected ? pad->x : 0.0f;
    if (!connected) {
        /* Keep the held state: a button still held when the link comes back
         * is not a new press. */
        game->pad_linked = false;
        return;
    }
    /* Press events from the receiver are authoritative (they also catch a press
     * that came and went between two samples). A held-state edge only counts
     * while the link is continuous. */
    const bool a_edge = pad->a_pressed || (game->pad_linked && pad->a && !game->pad_a);
    const bool start_edge = pad->start_pressed || (game->pad_linked && pad->start && !game->pad_start);
    pad_buttons(game, a_edge, start_edge);
    game->pad_a = pad->a;
    game->pad_start = pad->start;
    game->pad_linked = true;
}

void app_game_update(app_game_handle_t game)
{
    if (!game || game->world.paused) {
        return;
    }
    app_game_world_t *w = &game->world;
    const int32_t step_ms = (int32_t)(1000U / game->config.tick_hz);
    ++w->tick;
    if (w->phase != APP_GAME_PHASE_PLAY && w->phase != APP_GAME_PHASE_CRASH) {
        return;
    }
    float dy = w->scroll_speed * game->dt * (game->boost_ticks > 0 ? BOOST_FACTOR : 1.0f);
    if (w->phase == APP_GAME_PHASE_CRASH) {
        /* Brake to a stop so the wipeout stays on screen. */
        const float left = (float)(game->crash_ms - (CRASH_MS - CRASH_BRAKE_MS)) / (float)CRASH_BRAKE_MS;
        dy *= clampf(left, 0.0f, 1.0f);
    }
    if (w->phase == APP_GAME_PHASE_PLAY) {
        steer_skier(game);
        if (!w->airborne) {
            push_trail(game);            /* The tracks break while flying. */
        }
    } else {
        update_crash(game, step_ms, dy);
    }
    scroll_trail(game, dy);
    game->spawn_timer_ms -= step_ms;
    if (game->spawn_timer_ms <= 0) {
        spawn_next(game);
    }
    update_jump(game);
    for (int i = 0; i < APP_GAME_MAX_SHOWER; ++i) {
        w->shower[i].pos.y -= dy;        /* Flakes stay with the slope. */
    }
    update_items(game, dy);
    if (w->popup_life > 0.0f) {
        w->popup.y -= dy;
        w->popup_life -= game->dt / POPUP_LIFETIME_S;
    }
}

const app_game_world_t *app_game_world(app_game_handle_t game)
{
    return game ? &game->world : NULL;
}
