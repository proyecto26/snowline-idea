// SPDX-License-Identifier: MIT
/* Host test for the Snowline rules, no Engine or display needed:
 *   mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
 *      tests/model_test.c components/app_game/app_game.c -lm -o build-test/model_test && build-test/model_test */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include "app_game.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static const app_game_config_t CONFIG = {480, 480, 30, 0x534E4F57U};

/* Pines, other skiers and dogs get in the way; ramps would launch the skier,
 * so the gate autopilot avoids them too. */
static bool is_obstacle(const app_game_item_t *it, bool avoid_ramps)
{
    return it->alive && it->kind != APP_GAME_ITEM_GATE && (avoid_ramps || it->kind != APP_GAME_ITEM_RAMP);
}

/* Aim for the next gate's centre through a lane free of obstacles: a lane is
 * unsafe if something is near it ahead, or if reaching it cuts across
 * something about to reach the skier. */
static float lane_toward(const app_game_world_t *w, float goal, bool avoid_ramps)
{
    float target = w->skier.x, best_cost = 1e9f;
    for (float x = 24.0f; x <= 456.0f; x += 4.0f) {
        float cost = fabsf(x - goal) + 0.5f * fabsf(x - w->skier.x);
        /* Only what lies on the way counts, not a pine beside the skier on the other side. */
        const float lo = x < w->skier.x ? x - 14.0f : w->skier.x;
        const float hi = x < w->skier.x ? w->skier.x : x + 14.0f;
        for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
            const app_game_item_t *it = &w->items[i];
            const float dy = it->pos.y - w->skier.y;
            if (!is_obstacle(it, avoid_ramps) || dy < -12.0f || dy > 150.0f) {
                continue;
            }
            /* Another skier can be anywhere in its weave. */
            const float ox = it->kind == APP_GAME_ITEM_SKIER ? it->center_x : it->pos.x;
            const float reach = it->kind == APP_GAME_ITEM_SKIER ? 52.0f : 24.0f;
            if (fabsf(ox - x) < reach || (dy < 80.0f && ox > lo - reach + 24.0f && ox < hi + reach - 24.0f)) {
                cost += 10000.0f - 20.0f * dy;
            }
        }
        if (cost < best_cost) {
            best_cost = cost;
            target = x;
        }
    }
    return target;
}

static const app_game_item_t *next_of(const app_game_world_t *w, app_game_item_kind_t kind, float min_dy)
{
    const app_game_item_t *best = NULL;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        if (it->alive && it->kind == kind && !it->passed && it->pos.y - w->skier.y > min_dy &&
                (!best || it->pos.y < best->pos.y)) {
            best = it;
        }
    }
    return best;
}

static float autopilot_x(const app_game_world_t *w)
{
    const app_game_item_t *gate = next_of(w, APP_GAME_ITEM_GATE, 0.0f);
    return lane_toward(w, gate ? gate->pos.x + APP_GAME_GATE_WIDTH * 0.5f : w->skier.x, true);
}

/* Presses act at the start of the next tick, as in the game: JUMP, then a tick. */
static void jump(app_game_handle_t g)
{
    app_game_jump(g);
    app_game_update(g);
}

/* Tap the title card and let the run start. */
static void tap_to_start(app_game_handle_t g)
{
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
    app_game_update(g);
}

static int test_gates_score(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    app_game_set_pointer(g, 240, 420, true);   /* Below the title's TILT button. */
    app_game_set_pointer(g, 240, 420, false);
    const app_game_world_t *w = app_game_world(g);
    CHECK(w->phase == APP_GAME_PHASE_MENU);            /* Presses act at the next tick. */
    app_game_update(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    for (int t = 0; t < 30 * 90 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    printf("autopilot: phase=%d gates=%lu score=%lu speed=%.0f\n", (int)w->phase,
           (unsigned long)w->gates, (unsigned long)w->score, w->scroll_speed);
    CHECK(w->gates >= 3);
    CHECK(w->score == 10U * w->gates);
    CHECK(w->scroll_speed > 160.0f);
    app_game_destroy(&g);
    return 0;
}

static int test_tree_crash_then_over(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    tap_to_start(g);
    const app_game_world_t *w = app_game_world(g);
    int t = 0;
    for (; t < 30 * 60 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        /* Chase the nearest tree below the skier. */
        float target = w->skier.x, best = 1e9f;
        for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
            const app_game_item_t *it = &w->items[i];
            if (it->alive && it->kind == APP_GAME_ITEM_TREE && it->pos.y > w->skier.y && it->pos.y < best) {
                best = it->pos.y;
                target = it->pos.x;
            }
        }
        app_game_set_pointer(g, (int32_t)target, 300, true);
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_CRASH);
    app_game_set_pointer(g, 240, 300, false);
    for (int i = 0; i < 30 * 4; ++i) {
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_OVER);
    CHECK(w->skier.y > 40.0f);           /* The wipeout stays on screen. */
    app_game_set_pointer(g, 240, 420, true);
    app_game_update(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    app_game_destroy(&g);
    return 0;
}

static int test_tilt_and_pause(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    CHECK(w->tilt_enabled);
    app_game_set_tilt(g, 0.10f, 0.0f);                 /* Held at a slant: this is level. */
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
    for (int i = 0; i < 15; ++i) {
        app_game_update(g);
    }
    CHECK(fabsf(w->skier.x - 240.0f) < 1.0f);          /* Calibrated grip does not drift. */
    app_game_set_tilt(g, 0.45f, 0.0f);                 /* Sensor X is mirrored: skier goes left. */
    for (int i = 0; i < 15; ++i) {
        app_game_update(g);
    }
    CHECK(w->skier.x < 200.0f);
    const float x = w->skier.x;
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    const uint32_t tick = w->tick;
    app_game_update(g);
    CHECK(w->paused && w->tick == tick);               /* Paused at once: the world is frozen. */
    app_game_update(g);
    CHECK(w->tick == tick);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, true);   /* Resume re-levels. */
    app_game_update(g);
    CHECK(!w->paused);
    for (int i = 0; i < 15; ++i) {
        app_game_update(g);                            /* Finger still on RESUME: must not steer. */
    }
    CHECK(w->skier.x <= x + 1.0f && w->skier.x < 200.0f);   /* Never pulled toward x = 240. */
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, false);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_update(g);
    app_game_set_pointer(g, 240, APP_GAME_MENU_TILT_Y + 10, true);
    CHECK(!w->tilt_enabled);                           /* Toggles act at once. */
    app_game_set_pointer(g, 240, APP_GAME_MENU_TILT_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_QUIT_Y + 10, true);
    app_game_update(g);
    CHECK(w->phase == APP_GAME_PHASE_MENU && !w->paused && !w->tilt_enabled);
    app_game_destroy(&g);
    return 0;
}

/* One tick of receiver input with only P1 in a slot. */
static app_game_inputs_t solo(app_game_slot_status_t status, float x, bool a_pressed, bool start_pressed)
{
    app_game_inputs_t in = {.radio = APP_GAME_RADIO_LISTENING};
    in.pad[0] = (app_game_pad_t) {status, x, a_pressed, start_pressed};
    return in;
}

/* Report one receiver sample and run the tick that acts on it. */
static void pad_tick(app_game_handle_t g, const app_game_inputs_t *in)
{
    app_game_set_inputs(g, in);
    app_game_update(g);
}

static int test_joystick(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    CHECK(!w->pad_enabled);
    app_game_inputs_t p = solo(APP_GAME_SLOT_CONNECTED, 0.0f, true, false);
    pad_tick(g, &p);
    CHECK(w->phase == APP_GAME_PHASE_MENU && w->slot[0] == APP_GAME_SLOT_EMPTY);   /* PAD off: ignored. */

    /* The title's PAD toggle turns it on; A starts a run on press. */
    app_game_set_pointer(g, APP_GAME_PAD_BUTTON_X + 10, APP_GAME_TILT_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAD_BUTTON_X + 10, APP_GAME_TILT_BUTTON_Y + 10, false);
    CHECK(w->pad_enabled && w->phase == APP_GAME_PHASE_MENU);
    pad_tick(g, &p);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && w->slot[0] == APP_GAME_SLOT_CONNECTED && !w->airborne);
    CHECK(w->radio == APP_GAME_RADIO_LISTENING);
    CHECK(w->role[0] == (APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP) && w->role[1] == 0);

    /* Stick right steers right, and beats tilt. */
    app_game_set_tilt(g, -0.45f, 0.0f);
    p = solo(APP_GAME_SLOT_CONNECTED, 1.0f, false, false);
    for (int i = 0; i < 15; ++i) {
        pad_tick(g, &p);
    }
    CHECK(w->skier.x > 300.0f);

    /* A finger beats the stick. */
    for (int i = 0; i < 30; ++i) {
        app_game_set_pointer(g, 100, 420, true);
        pad_tick(g, &p);
    }
    CHECK(w->skier.x < 140.0f);
    app_game_set_pointer(g, 100, 420, false);

    /* START pauses on press, a sample without a press changes nothing, START
     * again resumes. */
    p = solo(APP_GAME_SLOT_CONNECTED, 0.0f, false, true);
    pad_tick(g, &p);
    CHECK(w->paused);
    p.pad[0].start_pressed = false;
    pad_tick(g, &p);
    CHECK(w->paused);
    p.pad[0].start_pressed = true;
    pad_tick(g, &p);
    CHECK(!w->paused);

    /* START pauses, A resumes and does not also jump. */
    pad_tick(g, &p);
    CHECK(w->paused);
    p = solo(APP_GAME_SLOT_CONNECTED, 0.0f, true, false);
    pad_tick(g, &p);
    CHECK(!w->paused && !w->airborne);

    /* Silence: the stick no longer steers and tilt takes over again. */
    const float x = w->skier.x;
    app_game_set_tilt(g, -0.9f, 0.0f);                 /* Resume re-levelled at -0.45. */
    p = solo(APP_GAME_SLOT_RESERVED, 0.0f, false, false);
    for (int i = 0; i < 15; ++i) {
        pad_tick(g, &p);
    }
    CHECK(w->slot[0] == APP_GAME_SLOT_RESERVED && w->skier.x > x);   /* Mirrored tilt goes right. */

    /* The pause menu's PAD entry turns it off and forgets the slots. */
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_update(g);
    app_game_set_pointer(g, 240, APP_GAME_MENU_PAD_Y + 10, true);
    CHECK(!w->pad_enabled && w->radio == APP_GAME_RADIO_OFF && w->slot[0] == APP_GAME_SLOT_EMPTY);
    CHECK(w->role[0] == 0);
    app_game_destroy(&g);
    return 0;
}

/* START pauses during the crash too; the frozen crash timer resumes intact. */
static int test_pause_during_crash(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    tap_to_start(g);
    for (int t = 0; t < 30 * 60 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        float target = w->skier.x, best = 1e9f;
        for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
            const app_game_item_t *it = &w->items[i];
            if (it->alive && it->kind == APP_GAME_ITEM_TREE && it->pos.y > w->skier.y && it->pos.y < best) {
                best = it->pos.y;
                target = it->pos.x;
            }
        }
        app_game_set_pointer(g, (int32_t)target, 300, true);
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_CRASH);
    app_game_set_pointer(g, 240, 300, false);
    app_game_set_pad_enabled(g, true);
    app_game_inputs_t p = solo(APP_GAME_SLOT_CONNECTED, 0.0f, false, true);
    pad_tick(g, &p);
    CHECK(w->paused && w->phase == APP_GAME_PHASE_CRASH);
    const uint32_t tick = w->tick;
    for (int i = 0; i < 30 * 5; ++i) {
        app_game_update(g);                            /* Five paused seconds. */
    }
    CHECK(w->tick == tick && w->phase == APP_GAME_PHASE_CRASH);
    pad_tick(g, &p);                                   /* START again resumes. */
    CHECK(!w->paused);
    for (int i = 0; i < 30 * 4; ++i) {
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_OVER);
    app_game_destroy(&g);
    return 0;
}

/* Chase the next pine and jump `lead` px before it reaches the skier. */
static int run_to_pine(app_game_handle_t g, float lead, int max_ticks)
{
    const app_game_world_t *w = app_game_world(g);
    for (int t = 0; t < max_ticks && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        const app_game_item_t *tree = next_of(w, APP_GAME_ITEM_TREE, lead - 6.0f);
        if (tree) {
            app_game_set_touch(g, 7, (int32_t)tree->pos.x, 300, true);
            if (!w->airborne && tree->pos.y - w->skier.y <= lead && tree->pos.y - w->skier.y > lead - 6.0f &&
                    fabsf(tree->pos.x - w->skier.x) < 3.0f) {
                jump(g);
                return t;
            }
        }
        app_game_update(g);
    }
    return -1;
}

static int test_jump_over_pine(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    tap_to_start(g);
    CHECK(run_to_pine(g, 36.0f, 30 * 60) >= 0);
    const uint32_t score = w->score;
    CHECK(w->airborne);
    jump(g);                                  /* No double jump. */
    int air = 0;
    while (w->airborne && air < 40) {
        app_game_update(g);
        ++air;
    }
    CHECK(air <= 18);
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    CHECK(w->score >= score + 5U && w->boosting);     /* The pine, maybe more under the same arc. */
    app_game_set_touch(g, 7, 240, 300, false);
    app_game_destroy(&g);
    return 0;
}

static int test_land_on_pine_crashes(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    tap_to_start(g);
    CHECK(run_to_pine(g, 100.0f, 30 * 60) >= 0);       /* Far too early: lands on it. */
    for (int i = 0; i < 40 && w->phase == APP_GAME_PHASE_PLAY; ++i) {
        app_game_update(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_CRASH);
    app_game_destroy(&g);
    return 0;
}

/* One finger steers while another taps JUMP, released in both orders. */
static int test_steer_and_jump_two_fingers(void)
{
    for (int order = 0; order < 2; ++order) {
        app_game_handle_t g = NULL;
        CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
        const app_game_world_t *w = app_game_world(g);
        app_game_set_touch(g, 11, 240, 420, true);     /* Starts the run and steers. */
        app_game_update(g);
        app_game_set_touch(g, 11, 100, 420, true);
        app_game_set_touch(g, 12, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, true);
        app_game_update(g);
        CHECK(w->airborne);
        for (int i = 0; i < 20; ++i) {
            app_game_set_touch(g, 12, APP_GAME_JUMP_BUTTON_X + 5, APP_GAME_JUMP_BUTTON_Y, true);
            app_game_update(g);
        }
        CHECK(w->skier.x < 150.0f);                    /* Steered to 100, not to the button. */
        if (order == 0) {
            app_game_set_touch(g, 11, 100, 420, false);
            app_game_set_touch(g, 12, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, false);
        } else {
            app_game_set_touch(g, 12, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, false);
            app_game_set_touch(g, 11, 100, 420, false);
        }
        const float x = w->skier.x;
        for (int i = 0; i < 10; ++i) {
            app_game_update(g);
        }
        CHECK(fabsf(w->skier.x - x) < 30.0f);          /* No jump toward the button after release. */
        app_game_set_touch(g, 13, 300, 420, true);     /* A fresh finger steers again. */
        for (int i = 0; i < 30; ++i) {
            app_game_update(g);
        }
        CHECK(w->skier.x > 250.0f);
        app_game_destroy(&g);
    }
    return 0;
}

static int test_pad_a_jumps(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    app_game_inputs_t p = solo(APP_GAME_SLOT_CONNECTED, 0.0f, true, false);
    pad_tick(g, &p);                                   /* Starts the run. */
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    pad_tick(g, &p);                                   /* A again: jump. */
    CHECK(w->airborne);
    app_game_destroy(&g);
    return 0;
}

static void start_with_seed(app_game_handle_t *g, uint32_t seed)
{
    app_game_config_t config = CONFIG;
    config.seed = seed;
    app_game_create(&config, g);
    tap_to_start(*g);
}

/* Steer around pines onto the next ramp; true once it launches the skier. */
static bool ride_to_ramp(app_game_handle_t g, int max_ticks)
{
    const app_game_world_t *w = app_game_world(g);
    for (int t = 0; t < max_ticks && w->phase == APP_GAME_PHASE_PLAY && !w->ramp_air; ++t) {
        const app_game_item_t *ramp = next_of(w, APP_GAME_ITEM_RAMP, 0.0f);
        app_game_set_pointer(g, (int32_t)(ramp ? lane_toward(w, ramp->pos.x, false) : autopilot_x(w)), 300, true);
        app_game_update(g);
    }
    return w->ramp_air && w->phase == APP_GAME_PHASE_PLAY;
}

/* Air time while steering for a safe landing; returns the ticks spent flying. */
static int fly_safely(app_game_handle_t g)
{
    const app_game_world_t *w = app_game_world(g);
    int air = 0;
    while (w->airborne && w->phase == APP_GAME_PHASE_PLAY && air < 60) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
        ++air;
    }
    return air;
}

static int test_ramp_launches_big_jump(void)
{
    app_game_handle_t g = NULL;
    start_with_seed(&g, CONFIG.seed);
    const app_game_world_t *w = app_game_world(g);
    CHECK(ride_to_ramp(g, 30 * 60));
    CHECK(w->airborne && !w->spinning);
    float peak = 0.0f;
    int air = 0;
    while (w->airborne && w->phase == APP_GAME_PHASE_PLAY && air < 60) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
        peak = fmaxf(peak, w->jump_height);
        ++air;
    }
    printf("ramp jump: air=%d ticks peak=%.1f px\n", air, peak);
    CHECK(air >= 34 && air <= 36);                     /* About 1.2 s, against 0.6 s on the ground. */
    CHECK(peak > 46.0f && peak <= 48.0f);
    CHECK(!w->ramp_air);
    app_game_destroy(&g);
    return 0;
}

/* A pine under a ramp jump is cleared like a small jump: +5 and the boost. */
static int test_ramp_jump_clears_pine(void)
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        if (!ride_to_ramp(g, 30 * 60)) {
            app_game_destroy(&g);
            continue;
        }
        const uint32_t score = w->score;
        const app_game_item_t *pine = next_of(w, APP_GAME_ITEM_TREE, 20.0f);
        bool under = false;
        for (int t = 0; t < 24 && pine && w->airborne; ++t) {   /* Line up under a pine. */
            app_game_set_pointer(g, (int32_t)pine->pos.x, 300, true);
            app_game_update(g);
            under = under || (pine->passed && w->phase == APP_GAME_PHASE_PLAY);
        }
        fly_safely(g);
        const bool cleared = under && w->score >= score + 5U && w->boosting && w->phase == APP_GAME_PHASE_PLAY;
        app_game_destroy(&g);
        if (cleared) {
            printf("ramp clears a pine: seed %lu\n", (unsigned long)seed);
            return 0;
        }
    }
    CHECK(!"no seed cleared a pine off a ramp");
    return 1;
}

static int test_spin_lands_for_bonus(void)
{
    app_game_handle_t g = NULL;
    start_with_seed(&g, CONFIG.seed);
    const app_game_world_t *w = app_game_world(g);
    CHECK(ride_to_ramp(g, 30 * 60));
    const uint32_t score = w->score;
    jump(g);                                  /* In a ramp jump, JUMP spins (one tick in). */
    CHECK(w->spinning && w->airborne);
    for (int t = 0; t < 8; ++t) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    CHECK(w->spinning && w->spin_angle > 170.0f && w->spin_angle < 190.0f);
    jump(g);                                  /* Already spinning: no change. */
    for (int t = 0; t < 8; ++t) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    CHECK(!w->spinning && w->spins == 1U && w->airborne);
    CHECK(w->score >= score + 25U && w->headline_life > 0.0f);
    CHECK(w->headline[0] == '3' && w->headline[3] == '!');
    fly_safely(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    jump(g);                                  /* Back on the ground: a small jump, no spin. */
    CHECK(w->airborne && !w->spinning && !w->ramp_air);
    app_game_destroy(&g);
    return 0;
}

/* Tandem: off a ramp, P2's A spins and P1's A does nothing. */
static int test_p2_spins_off_ramp(void)
{
    app_game_handle_t g = NULL;
    start_with_seed(&g, CONFIG.seed);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    app_game_inputs_t in = {.radio = APP_GAME_RADIO_LISTENING};
    in.pad[0].status = in.pad[1].status = APP_GAME_SLOT_CONNECTED;
    app_game_set_inputs(g, &in);
    CHECK(ride_to_ramp(g, 30 * 60));
    in.pad[0].a_pressed = true;
    pad_tick(g, &in);
    CHECK(w->ramp_air && !w->spinning);
    in.pad[0].a_pressed = false;
    in.pad[1].a_pressed = true;
    pad_tick(g, &in);
    CHECK(w->spinning && w->jumps == 1U);
    app_game_destroy(&g);
    return 0;
}

static int test_land_mid_spin_crashes(void)
{
    app_game_handle_t g = NULL;
    start_with_seed(&g, CONFIG.seed);
    const app_game_world_t *w = app_game_world(g);
    CHECK(ride_to_ramp(g, 30 * 60));
    for (int t = 0; t < 30; ++t) {                     /* 6 ticks of air left, a spin needs 18. */
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    CHECK(w->airborne && w->phase == APP_GAME_PHASE_PLAY);
    const uint32_t score = w->score;
    jump(g);
    CHECK(w->spinning);
    fly_safely(g);
    CHECK(w->phase == APP_GAME_PHASE_CRASH && w->spins == 0U && w->score == score);
    app_game_destroy(&g);
    return 0;
}

/* Steer onto the next `kind` ahead, avoiding everything else, until it is
 * `lead` px below the skier and lined up within `align` px. Returns the item,
 * or NULL if the run ended or nothing came. */
static const app_game_item_t *meet(app_game_handle_t g, app_game_item_kind_t kind, float lead, float align,
                                   int max_ticks)
{
    const app_game_world_t *w = app_game_world(g);
    for (int t = 0; t < max_ticks && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        const app_game_item_t *it = next_of(w, kind, lead - 8.0f);
        const app_game_item_t *close = next_of(w, kind, -4.0f);
        if (close && close->pos.y - w->skier.y <= lead && fabsf(close->pos.x - w->skier.x) < align) {
            return close;
        }
        float x = autopilot_x(w);
        if (it) {
            /* Lead a dog by where it will be when it reaches the skier's line. */
            const float eta = (it->pos.y - w->skier.y) / w->scroll_speed;
            x = it->pos.x + (it->kind == APP_GAME_ITEM_DOG ? it->vx * eta : 0.0f);
        }
        app_game_set_pointer(g, (int32_t)x, 300, true);
        app_game_update(g);
    }
    return NULL;
}

static int test_skier_collision_crashes(void)
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        const app_game_item_t *npc = meet(g, APP_GAME_ITEM_SKIER, 40.0f, 30.0f, 30 * 60);
        bool crashed = false;
        for (int t = 0; npc && t < 30 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
            app_game_set_pointer(g, (int32_t)npc->pos.x, 300, true);
            app_game_update(g);
            crashed = w->phase == APP_GAME_PHASE_CRASH && fabsf(npc->pos.y - w->skier.y) < 12.0f;
        }
        app_game_destroy(&g);
        if (crashed) {
            printf("skier collision: seed %lu\n", (unsigned long)seed);
            return 0;
        }
    }
    CHECK(!"no seed ran into another skier");
    return 1;
}

static int test_jump_over_skier(void)
{
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        const app_game_item_t *npc = meet(g, APP_GAME_ITEM_SKIER, 18.0f, 4.0f, 30 * 60);
        bool ok = false;
        if (npc && npc->pos.y - w->skier.y > 10.0f) {
            const uint32_t score = w->score;
            jump(g);
            for (int t = 0; t < 18 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
                app_game_set_pointer(g, (int32_t)npc->pos.x, 300, true);
                app_game_update(g);
            }
            ok = w->phase == APP_GAME_PHASE_PLAY && npc->passed && w->score >= score + 5U && !w->boosting;
        }
        app_game_destroy(&g);
        if (ok) {
            printf("jump over a skier: seed %lu\n", (unsigned long)seed);
            return 0;
        }
    }
    CHECK(!"no seed jumped another skier");
    return 1;
}

/* A dog trips the skier: half speed and a wobble for 0.8 s, never a crash. */
static int test_dog_stumble(void)
{
    for (uint32_t seed = 1; seed <= 60; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        const app_game_item_t *dog = meet(g, APP_GAME_ITEM_DOG, 30.0f, 20.0f, 30 * 60);
        const float vx = dog ? dog->vx : 0.0f;
        bool stumbled = false;
        for (int t = 0; dog && t < 20 && w->phase == APP_GAME_PHASE_PLAY && !w->stumbling; ++t) {
            app_game_set_pointer(g, (int32_t)dog->pos.x, 300, true);
            app_game_update(g);
            stumbled = w->stumbling;
        }
        if (!stumbled) {
            app_game_destroy(&g);
            continue;
        }
        const uint32_t score = w->score;
        CHECK(w->phase == APP_GAME_PHASE_PLAY && dog->passed);
        app_game_set_pointer(g, (int32_t)w->skier.x, 300, true);
        const float y0 = dog->pos.y;
        app_game_update(g);
        const float step = y0 - dog->pos.y;            /* Slope travel in one tick. */
        CHECK(step > 0.4f * w->scroll_speed / 30.0f && step < 0.6f * w->scroll_speed / 30.0f);
        CHECK(fabsf(dog->vx) > fabsf(vx) * 1.9f);       /* Startled: runs off twice as fast. */
        float wobble = 0.0f;
        int t = 1;
        for (; t < 40 && w->stumbling; ++t) {
            wobble = fmaxf(wobble, fabsf(w->wobble));
            app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
            app_game_update(g);
        }
        printf("dog stumble: seed %lu, %d ticks, wobble %.0f deg\n", (unsigned long)seed, t, wobble);
        CHECK(t >= 22 && t <= 24 && wobble > 10.0f);
        CHECK(w->score == score);
        app_game_destroy(&g);
        return 0;
    }
    CHECK(!"no seed ran into a dog");
    return 1;
}

static int test_jump_over_dog(void)
{
    for (uint32_t seed = 1; seed <= 60; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        const app_game_item_t *dog = meet(g, APP_GAME_ITEM_DOG, 30.0f, 6.0f, 30 * 60);
        bool ok = false;
        if (dog && dog->pos.y - w->skier.y > 20.0f) {
            const uint32_t score = w->score;
            jump(g);
            for (int t = 0; t < 18 && w->phase == APP_GAME_PHASE_PLAY && !dog->passed; ++t) {
                app_game_set_pointer(g, (int32_t)dog->pos.x, 300, true);
                app_game_update(g);
            }
            ok = dog->passed && !w->stumbling && w->score >= score + 10U && w->popup_life > 0.0f &&
                 w->popup_points == 10U;
        }
        app_game_destroy(&g);
        if (ok) {
            printf("jump over a dog: seed %lu\n", (unsigned long)seed);
            return 0;
        }
    }
    CHECK(!"no seed jumped a dog");
    return 1;
}

/* Other skiers swing around gates and dogs never run through one. */
static int test_gates_stay_clear(void)
{
    int skiers = 0, dogs = 0;
    for (uint32_t seed = 1; seed <= 12; ++seed) {
        app_game_handle_t g = NULL;
        start_with_seed(&g, seed);
        const app_game_world_t *w = app_game_world(g);
        for (int t = 0; t < 30 * 90 && w->phase == APP_GAME_PHASE_PLAY; ++t) {
            app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
            app_game_update(g);
            for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
                const app_game_item_t *gate = &w->items[i];
                if (!gate->alive || gate->kind != APP_GAME_ITEM_GATE) {
                    continue;
                }
                for (int j = 0; j < APP_GAME_MAX_ITEMS; ++j) {
                    const app_game_item_t *it = &w->items[j];
                    const float dy = fabsf(it->pos.y - gate->pos.y);
                    if (it->alive && it->kind == APP_GAME_ITEM_SKIER && dy < 12.0f) {
                        CHECK(it->pos.x < gate->pos.x - 8.0f || it->pos.x > gate->pos.x + APP_GAME_GATE_WIDTH + 8.0f);
                    }
                    if (it->alive && it->kind == APP_GAME_ITEM_DOG) {
                        CHECK(dy > 40.0f);
                    }
                }
            }
            for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
                skiers += w->items[i].alive && w->items[i].kind == APP_GAME_ITEM_SKIER;
                dogs += w->items[i].alive && w->items[i].kind == APP_GAME_ITEM_DOG;
            }
        }
        app_game_destroy(&g);
    }
    printf("gates clear: %d skier-ticks, %d dog-ticks seen\n", skiers, dogs);
    CHECK(skiers > 0 && dogs > 0);
    return 0;
}

static void tap(app_game_handle_t g, int32_t x, int32_t y)
{
    app_game_set_pointer(g, x, y, true);
    app_game_set_pointer(g, x, y, false);
    app_game_update(g);
}

/* CH starts on 1 and cycles 1, 6, 11 from the title card and the pause menu,
 * survives quitting to the title, and never toggles TILT or PAD or starts a run. */
static int test_channel(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    CHECK(w->channel == APP_GAME_DEFAULT_CHANNEL && w->channel == 1);
    const int32_t ch_x = APP_GAME_CH_BUTTON_X + APP_GAME_CH_BUTTON_W / 2, row_y = APP_GAME_TILT_BUTTON_Y + 10;
    const uint8_t cycle[] = {6, 11, 1, 6};
    for (unsigned i = 0; i < sizeof(cycle); ++i) {
        tap(g, ch_x, row_y);
        CHECK(w->channel == cycle[i]);
        CHECK(w->phase == APP_GAME_PHASE_MENU && w->tilt_enabled && !w->pad_enabled);
    }
    tap(g, APP_GAME_CH_BUTTON_X, row_y);                       /* Left and right edges. */
    tap(g, APP_GAME_CH_BUTTON_X + APP_GAME_CH_BUTTON_W - 1, row_y);
    CHECK(w->channel == 1 && w->phase == APP_GAME_PHASE_MENU);
    tap(g, APP_GAME_TILT_BUTTON_X + APP_GAME_TILT_BUTTON_W - 1, row_y);   /* TILT's right edge. */
    CHECK(!w->tilt_enabled && w->channel == 1);
    tap(g, APP_GAME_PAD_BUTTON_X + APP_GAME_TILT_BUTTON_W - 1, row_y);    /* PAD's right edge. */
    CHECK(w->pad_enabled && w->channel == 1 && w->phase == APP_GAME_PHASE_MENU);
    app_game_next_channel(g);
    app_game_next_channel(NULL);
    CHECK(w->channel == 6);
    tap_to_start(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && w->channel == 6);
    tap(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10);
    CHECK(w->paused);
    tap(g, APP_GAME_MENU_CH_X + 10, APP_GAME_MENU_PAD_Y + 10);
    CHECK(w->channel == 11 && w->paused && w->pad_enabled);
    tap(g, APP_GAME_MENU_BUTTON_X + APP_GAME_MENU_PAD_W + 2, APP_GAME_MENU_PAD_Y + 10);   /* The gap. */
    CHECK(w->channel == 11 && w->paused && w->pad_enabled);
    tap(g, APP_GAME_MENU_BUTTON_X + APP_GAME_MENU_PAD_W - 1, APP_GAME_MENU_PAD_Y + 10);
    CHECK(!w->pad_enabled && w->channel == 11);
    tap(g, 240, APP_GAME_MENU_QUIT_Y + 10);
    CHECK(w->phase == APP_GAME_PHASE_MENU && w->channel == 11);
    app_game_reset(g);
    CHECK(w->channel == 11);                                   /* Kept until the board restarts. */
    app_game_destroy(&g);
    return 0;
}

int main(void)
{
    if (test_gates_score() || test_tree_crash_then_over() || test_tilt_and_pause() || test_channel() || test_joystick() || test_pause_during_crash() || test_jump_over_pine() ||
            test_land_on_pine_crashes() || test_steer_and_jump_two_fingers() || test_pad_a_jumps() ||
            test_ramp_launches_big_jump() || test_ramp_jump_clears_pine() || test_spin_lands_for_bonus() || test_p2_spins_off_ramp() ||
            test_land_mid_spin_crashes() || test_skier_collision_crashes() || test_jump_over_skier() ||
            test_dog_stumble() || test_jump_over_dog() || test_gates_stay_clear()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
