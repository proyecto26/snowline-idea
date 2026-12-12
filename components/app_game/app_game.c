// SPDX-License-Identifier: MIT
/* Snowline rules: the slope scrolls up past a skier held near the top of the
 * screen. Trees end the run, snow bumps are scenery, and passing between the
 * two flags of a gate scores. Pure C, no rendering. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "include/app_game.h"

/* Layout, in pixels. */
#define SKIER_Y              150.0f
#define SKIER_MIN_X          16.0f
#define SPAWN_MARGIN_Y       24.0f   /* New objects start below the bottom edge. */
#define GATE_EDGE_MARGIN     16.0f
#define GATE_CLEAR_Y         56.0f   /* Trees this close to a new gate are removed. */
#define DESPAWN_Y            (-40.0f)

/* Motion, in pixels per second. */
#define START_SCROLL         120.0f
#define MAX_SCROLL           240.0f
#define SCROLL_STEP          3.0f    /* Added after every gate. */
#define STEER_GAIN           3.0f    /* Lateral speed per pixel of distance, 1/s. */
#define SKIER_MAX_SPEED      360.0f
#define LEAN_SPEED           20.0f   /* Slower than this skis straight. */

/* Spawning, in milliseconds. */
#define SPAWN_MIN_MS         250
#define SPAWN_MAX_MS         330
#define SPAWN_FLOOR_MS       90
#define SPAWN_STEP_MS        6
#define GATE_EVERY           20      /* Objects between gates. */
#define GATE_PAUSE_MS        500     /* Extra gap after a gate. */

/* Hit boxes, half extents around each anchor. */
#define SKIER_HALF_W         6.0f
#define SKIER_HALF_H         5.0f
#define TREE_HALF_W          5.0f
#define TREE_HALF_H          4.0f
#define GATE_INSET           4.0f    /* Passing must clear the poles by this much. */

#define GATE_POINTS          10U
#define CRASH_MS             3000
#define CRASH_BRAKE_MS       600     /* The slope slows to a stop over this time. */
#define SKIS_SPIN_DEG_S      540.0f
#define POPUP_LIFETIME_S     0.8f

struct app_game {
    app_game_config_t config;
    app_game_world_t world;
    float dt;
    float skier_vx;
    float target_x;
    float skis_vx;
    int32_t pointer_x, pointer_y;
    bool pointer_down;
    bool press_latched;          /* Ignore a held press carried across screens. */
    uint32_t rng;
    int32_t spawn_timer_ms;
    int32_t spawn_min_ms, spawn_max_ms;
    uint32_t spawn_count;
    int32_t crash_ms;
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

/* A gate keeps its opening fair: nearby trees inside its span are removed. */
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
        app_game_item_t *tree = &g->world.items[i];
        if (tree->alive && tree->kind == APP_GAME_ITEM_TREE &&
                fabsf(tree->pos.y - y) < GATE_CLEAR_Y &&
                tree->pos.x > x - 2.0f * TREE_HALF_W &&
                tree->pos.x < x + (float)APP_GAME_GATE_WIDTH + 2.0f * TREE_HALF_W) {
            tree->alive = false;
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
    app_game_item_t *item = free_item(g);
    if (item) {
        /* Two trees for every bump. */
        const app_game_item_kind_t kind = rng_next(g) % 3U ? APP_GAME_ITEM_TREE : APP_GAME_ITEM_BUMP;
        place_item(item, kind, (float)rng_between(g, -10, (int32_t)g->config.width + 10), y);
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
}

static void steer_skier(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (g->pointer_down) {
        g->target_x = (float)g->pointer_x;
    }
    g->skier_vx = clampf(STEER_GAIN * (g->target_x - w->skier.x), -SKIER_MAX_SPEED, SKIER_MAX_SPEED);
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
        w->popup.x = gate->pos.x + (float)APP_GAME_GATE_WIDTH * 0.5f;
        w->popup.y = w->skier.y - 24.0f;
        w->popup_life = 1.0f;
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
        } else if (item->kind == APP_GAME_ITEM_TREE && hits_tree(w, item)) {
            crash(g);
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
        g->press_latched = g->pointer_down;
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
    memset(w, 0, sizeof(*w));
    w->phase = APP_GAME_PHASE_MENU;
    w->best = best;
    w->scroll_speed = START_SCROLL;
    w->skier.x = (float)game->config.width * 0.5f;
    w->skier.y = SKIER_Y;
    game->rng = game->config.seed ? game->config.seed : 0x2545F491U;
    game->press_latched = game->pointer_down;
}

void app_game_set_paused(app_game_handle_t game, bool paused)
{
    if (game) {
        game->world.paused = paused;
    }
}

void app_game_set_pointer(app_game_handle_t game, int32_t x, int32_t y, bool pressed)
{
    if (!game) {
        return;
    }
    const int32_t max_x = game->config.width - 1, max_y = game->config.height - 1;
    game->pointer_x = x < 0 ? 0 : (x > max_x ? max_x : x);
    game->pointer_y = y < 0 ? 0 : (y > max_y ? max_y : y);
    const bool new_press = pressed && !game->pointer_down && !game->press_latched;
    game->pointer_down = pressed;
    if (!pressed) {
        game->press_latched = false;
    }
    const app_game_phase_t phase = game->world.phase;
    if (new_press && !game->world.paused &&
            (phase == APP_GAME_PHASE_MENU || phase == APP_GAME_PHASE_OVER)) {
        start_run(game);
    }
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
    float dy = w->scroll_speed * game->dt;
    if (w->phase == APP_GAME_PHASE_CRASH) {
        /* Brake to a stop so the wipeout stays on screen. */
        const float left = (float)(game->crash_ms - (CRASH_MS - CRASH_BRAKE_MS)) / (float)CRASH_BRAKE_MS;
        dy *= clampf(left, 0.0f, 1.0f);
    }
    if (w->phase == APP_GAME_PHASE_PLAY) {
        steer_skier(game);
        push_trail(game);
    } else {
        update_crash(game, step_ms, dy);
    }
    scroll_trail(game, dy);
    game->spawn_timer_ms -= step_ms;
    if (game->spawn_timer_ms <= 0) {
        spawn_next(game);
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
