// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>
#include "include/app_game_runtime.h"
/* Engine Host accepts source lists, not component include paths. Reference only
 * the model's public header so these translation units work on both targets. */
#include "../app_game/include/app_game.h"
#include "../pad_rx/include/pad_rx.h"
#include "private/game_config.h"
#include "private/game_view.h"
#include "private/pad_input.h"
#include "raylib_lite_raylib.h"

typedef struct {
    app_game_handle_t game;
    uint8_t channel;        /* Last CH setting handed to the receiver; 0 before the first. */
} host_state_t;

static int initialize(void *value, const char *asset_root)
{
    (void)asset_root;
    host_state_t *state = value;
    const app_game_config_t config = {GAME_WIDTH, GAME_HEIGHT, GAME_TICK_HZ, GAME_SEED};
    if (app_game_create(&config, &state->game) != APP_GAME_OK) {
        return -1;
    }
    InitWindow(GAME_WIDTH, GAME_HEIGHT, GAME_TITLE);
    SetTargetFPS(GAME_TICK_HZ);
    return 0;
}

static void shutdown(void *value)
{
    host_state_t *state = value;
    app_game_destroy(&state->game);
}

static void input(void *value, const raylib_lite_game_input_v1_t *event)
{
    host_state_t *state = value;
    if (!event) {
        return;
    }
    /* Two fingers: one steers while the other taps JUMP; the model keys them by track. */
    if (event->type == RAYLIB_LITE_GAME_INPUT_POINTER) {
        app_game_set_touch(state->game, event->track_id, event->x, event->y, event->pressed);
    } else if (event->type == RAYLIB_LITE_GAME_INPUT_IMU) {
        app_game_set_tilt(state->game, event->value_x, event->value_y);
    } else if (event->type == RAYLIB_LITE_GAME_INPUT_CONTROL) {
        switch (event->code) {
        case RAYLIB_LITE_GAME_CONTROL_PAUSE: app_game_set_paused(state->game, true); break;
        case RAYLIB_LITE_GAME_CONTROL_RESUME: app_game_set_paused(state->game, false); break;
        case RAYLIB_LITE_GAME_CONTROL_RESET: app_game_reset(state->game); break;
        default: break;
        }
    } else if (event->type == RAYLIB_LITE_GAME_INPUT_ACTION && event->pressed) {
        if (event->code == GAME_ACTION_JUMP) {
            app_game_jump(state->game);
        }
        if (event->code == GAME_ACTION_RESET) {
            app_game_reset(state->game);
        }
        if (event->code == GAME_ACTION_PAUSE) {
            app_game_toggle_pause(state->game);
        }
    }
}

/* Follow the PAD and CH settings, open joining while a card is up, and pass
 * both slots to the model before each tick. The channel is handed over only
 * when it changes. The receiver is read every tick, also while paused, so
 * START or A can resume. */
static void sync_pads(host_state_t *state)
{
    app_game_handle_t game = state->game;
    const app_game_world_t *world = app_game_world(game);
    if (!world) {
        return;
    }
    if (world->channel != state->channel) {
        pad_rx_set_channel(world->channel);
        state->channel = world->channel;
    }
    pad_rx_set_enabled(world->pad_enabled);
    pad_rx_set_join_open(world->pad_enabled && pad_input_join_open(world));
    pad_rx_slot_t slots[PAD_RX_MAX_SLOTS];
    const pad_rx_radio_t radio = pad_rx_read_slots(slots);
    app_game_inputs_t inputs;
    pad_input_from_slots(radio, slots, &inputs);
    app_game_set_inputs(game, &inputs);
}

static void update(void *value)
{
    host_state_t *state = value;
    sync_pads(state);
    app_game_update(state->game);
}

static int render(void *value)
{
    const app_game_world_t *world = app_game_world(((host_state_t *)value)->game);
    if (!world) {
        return -1;
    }
    BeginDrawing();
    if (!raylib_lite_raylib_frame_available()) {
        EndDrawing();
        return -1;
    }
    ClearBackground(BLACK);
    game_view_draw(world, GAME_WIDTH, GAME_HEIGHT);
    EndDrawing();
    return 0;
}

static const char *phase_name(app_game_phase_t phase)
{
    static const char *const names[] = {"menu", "play", "crash", "over"};
    return (unsigned)phase < sizeof(names) / sizeof(names[0]) ? names[phase] : "unknown";
}

static const char *avalanche_name(app_game_avalanche_t state)
{
    static const char *const names[] = {"none", "warning", "chase", "receding"};
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}

static const char *rescue_name(app_game_rescue_t state)
{
    static const char *const names[] = {"none", "tumble", "wave"};
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}

static const char *radio_name(app_game_radio_t radio)
{
    static const char *const names[] = {"off", "starting", "listening", "no_radio"};
    return (unsigned)radio < sizeof(names) / sizeof(names[0]) ? names[radio] : "unknown";
}

static const char *slot_name(app_game_slot_status_t slot)
{
    static const char *const names[] = {"empty", "connected", "reserved"};
    return (unsigned)slot < sizeof(names) / sizeof(names[0]) ? names[slot] : "unknown";
}

static const char *role_name(uint8_t role)
{
    static const char *const names[] = {"none", "steer", "jump", "steer+jump"};
    return names[role & (APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP)];
}

static uint32_t state_hash(const void *value)
{
    const app_game_world_t *w = app_game_world(((const host_state_t *)value)->game);
    if (!w) {
        return 0;
    }
    /* Hash named fields, avoiding platform-dependent struct padding. */
    uint32_t hash = w->tick;
    hash = hash * 31U + (uint32_t)w->phase;
    hash = hash * 31U + w->score;
    hash = hash * 31U + w->gates;
    hash = hash * 31U + (uint32_t)(int32_t)w->skier.x;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        hash = hash * 31U + (w->items[i].alive ? (uint32_t)(int32_t)w->items[i].pos.y : 0U);
    }
    hash = hash * 31U + w->spins;
    hash = hash * 31U + (uint32_t)w->avalanche;
    hash = hash * 31U + (uint32_t)(int32_t)w->avalanche_y;
    hash = hash * 31U + w->buried;
    hash = hash * 31U + w->tilt_enabled;
    hash = hash * 31U + w->pad_enabled;
    return hash * 31U + w->paused;
}

static int state_json(const void *value, char *output, size_t capacity)
{
    if (!output || !capacity) {
        return -1;
    }
    const app_game_world_t *w = app_game_world(((const host_state_t *)value)->game);
    if (!w) {
        return -1;
    }
    int items = 0, skiers = 0, dogs = 0;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        items += w->items[i].alive ? 1 : 0;
        skiers += w->items[i].alive && w->items[i].kind == APP_GAME_ITEM_SKIER ? 1 : 0;
        dogs += w->items[i].alive && w->items[i].kind == APP_GAME_ITEM_DOG ? 1 : 0;
    }
    int size = snprintf(output, capacity,
                        "{\"phase\":\"%s\",\"paused\":%s,\"tick\":%lu,\"score\":%lu,"
                        "\"best\":%lu,\"gates\":%lu,\"airborne\":%s,\"boosting\":%s,\"ramp_air\":%s,\"spinning\":%s,\"spins\":%lu,\"jumps\":%lu,"
                        "\"stumbling\":%s,\"skiers\":%d,\"dogs\":%d,"
                        "\"avalanche\":\"%s\",\"avalanche_y\":%d,\"avalanches\":%lu,\"rescue\":\"%s\",\"buried\":%s,\"tilt\":%s,\"pad\":%s,\"channel\":%u,\"radio\":\"%s\",\"p1\":\"%s\",\"p2\":\"%s\",\"p1_role\":\"%s\",\"p2_role\":\"%s\",\"items\":%d,\"speed\":%d,"
                        "\"skier_x\":%d,\"skier_y\":%d,\"state_hash\":\"%08lx\"}",
                        phase_name(w->phase), w->paused ? "true" : "false",
                        (unsigned long)w->tick, (unsigned long)w->score, (unsigned long)w->best,
                        (unsigned long)w->gates, w->airborne ? "true" : "false",
                        w->boosting ? "true" : "false", w->ramp_air ? "true" : "false",
                        w->spinning ? "true" : "false", (unsigned long)w->spins, (unsigned long)w->jumps,
                        w->stumbling ? "true" : "false", skiers, dogs,
                        avalanche_name(w->avalanche), (int)w->avalanche_y, (unsigned long)w->avalanches,
                        rescue_name(w->rescue), w->buried ? "true" : "false", w->tilt_enabled ? "true" : "false",
                        w->pad_enabled ? "true" : "false", (unsigned)w->channel, radio_name(w->radio), slot_name(w->slot[0]), slot_name(w->slot[1]),
                        role_name(w->role[0]), role_name(w->role[1]), items, (int)w->scroll_speed,
                        (int)w->skier.x, (int)w->skier.y, (unsigned long)state_hash(value));
    return size < 0 || (size_t)size >= capacity ? -1 : size;
}

static const raylib_lite_game_module_v1_t s_module = {
    .descriptor = {
        RAYLIB_LITE_GAME_MODULE_ABI_V1, GAME_NAME, GAME_TITLE,
        GAME_WIDTH, GAME_HEIGHT, GAME_TICK_HZ, APP_GAME_MAX_TOUCHES
    },
    .state_size = sizeof(host_state_t),
    .initialize = initialize, .shutdown = shutdown, .input = input,
    .update = update, .render = render,
    .state_hash = state_hash, .state_json = state_json,
};

const raylib_lite_game_module_v1_t *app_game_runtime_module(void)
{
    return &s_module;
}
