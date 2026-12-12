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

/* Pines collide; ramps would launch the skier, so the gate autopilot avoids them too. */
static bool is_obstacle(const app_game_item_t *it, bool avoid_ramps)
{
    return it->alive && (it->kind == APP_GAME_ITEM_TREE || (avoid_ramps && it->kind == APP_GAME_ITEM_RAMP));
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
            if (fabsf(it->pos.x - x) < 24.0f || (dy < 80.0f && it->pos.x > lo && it->pos.x < hi)) {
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

static int test_gates_score(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    app_game_set_pointer(g, 240, 420, true);   /* Below the title's TILT button. */
    app_game_set_pointer(g, 240, 420, false);
    const app_game_world_t *w = app_game_world(g);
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
    app_game_set_pointer(g, 240, 420, true);   /* Below the title's TILT button. */
    app_game_set_pointer(g, 240, 420, false);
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
    CHECK(w->paused);
    const uint32_t tick = w->tick;
    app_game_update(g);
    CHECK(w->tick == tick);                            /* Paused world is frozen. */
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, true);   /* Resume re-levels. */
    CHECK(!w->paused);
    for (int i = 0; i < 15; ++i) {
        app_game_update(g);                            /* Finger still on RESUME: must not steer. */
    }
    CHECK(w->skier.x <= x + 1.0f && w->skier.x < 200.0f);   /* Never pulled toward x = 240. */
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, false);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_TILT_Y + 10, true);
    CHECK(!w->tilt_enabled);
    app_game_set_pointer(g, 240, APP_GAME_MENU_TILT_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_QUIT_Y + 10, true);
    CHECK(w->phase == APP_GAME_PHASE_MENU && !w->paused && !w->tilt_enabled);
    app_game_destroy(&g);
    return 0;
}

static app_game_pad_t pad(app_game_pad_status_t status, float x, bool a, bool start)
{
    return (app_game_pad_t) {status, x, a, start, false, false};
}

static int test_joystick(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    CHECK(!w->pad_enabled);
    app_game_pad_t p = pad(APP_GAME_PAD_CONNECTED, 0.0f, true, false);
    app_game_set_pad(g, &p);
    CHECK(w->phase == APP_GAME_PHASE_MENU);            /* PAD off: ignored. */

    /* The title's PAD toggle turns it on; A starts a run on press. */
    app_game_set_pointer(g, APP_GAME_PAD_BUTTON_X + 10, APP_GAME_TILT_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAD_BUTTON_X + 10, APP_GAME_TILT_BUTTON_Y + 10, false);
    CHECK(w->pad_enabled && w->phase == APP_GAME_PHASE_MENU);
    p = pad(APP_GAME_PAD_CONNECTED, 0.0f, true, false);
    p.a_pressed = true;                                /* The receiver reports the first press. */
    app_game_set_pad(g, &p);
    p.a_pressed = false;
    CHECK(w->phase == APP_GAME_PHASE_PLAY && w->pad_status == APP_GAME_PAD_CONNECTED);

    /* Stick right steers right, and beats tilt. */
    app_game_set_tilt(g, -0.45f, 0.0f);
    p = pad(APP_GAME_PAD_CONNECTED, 1.0f, true, false);
    for (int i = 0; i < 15; ++i) {
        app_game_set_pad(g, &p);
        app_game_update(g);
    }
    CHECK(w->skier.x > 300.0f);

    /* A finger beats the stick. */
    for (int i = 0; i < 30; ++i) {
        app_game_set_pointer(g, 100, 420, true);
        app_game_set_pad(g, &p);
        app_game_update(g);
    }
    CHECK(w->skier.x < 140.0f);
    app_game_set_pointer(g, 100, 420, false);

    /* START pauses on press, START again resumes. */
    p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, true);
    app_game_set_pad(g, &p);
    CHECK(w->paused);
    app_game_set_pad(g, &p);                           /* Still held: no change. */
    CHECK(w->paused);
    p.start = false;
    app_game_set_pad(g, &p);
    p.start = true;
    app_game_set_pad(g, &p);
    CHECK(!w->paused);

    /* START pressed and released between two samples still pauses, once. */
    p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, false);
    p.start_pressed = true;
    app_game_set_pad(g, &p);
    CHECK(w->paused);
    p.start_pressed = false;
    app_game_set_pad(g, &p);
    CHECK(w->paused);
    p.a_pressed = true;                                /* A resumes. */
    app_game_set_pad(g, &p);
    CHECK(!w->paused);

    /* Silence: the stick no longer steers and tilt takes over again. */
    const float x = w->skier.x;
    app_game_set_tilt(g, -0.9f, 0.0f);                 /* Resume re-levelled at -0.45. */
    p = pad(APP_GAME_PAD_WAITING, 1.0f, false, false);
    for (int i = 0; i < 15; ++i) {
        app_game_set_pad(g, &p);
        app_game_update(g);
    }
    CHECK(w->pad_status == APP_GAME_PAD_WAITING && w->skier.x > x);   /* Mirrored tilt goes right. */

    /* The pause menu's PAD entry turns it off. */
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    app_game_set_pointer(g, 240, APP_GAME_MENU_PAD_Y + 10, true);
    CHECK(!w->pad_enabled && w->pad_status == APP_GAME_PAD_OFF);
    app_game_destroy(&g);
    return 0;
}

/* Seldon review: a held START across a link timeout must not act twice. */
static int test_reconnect_is_not_a_press(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    app_game_pad_t p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, false);
    p.a_pressed = true;
    app_game_set_pad(g, &p);                           /* A starts a run. */
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, true);
    p.start_pressed = true;
    app_game_set_pad(g, &p);
    CHECK(w->paused);
    p = pad(APP_GAME_PAD_WAITING, 0.0f, false, false); /* Link drops, START still held. */
    app_game_set_pad(g, &p);
    p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, true);
    app_game_set_pad(g, &p);                           /* Back, held, no press event. */
    CHECK(w->paused);
    app_game_destroy(&g);
    return 0;
}

/* START pauses during the crash too; the frozen crash timer resumes intact. */
static int test_pause_during_crash(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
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
    app_game_pad_t p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, false);
    p.start_pressed = true;
    app_game_set_pad(g, &p);
    CHECK(w->paused);
    const uint32_t tick = w->tick;
    for (int i = 0; i < 30 * 5; ++i) {
        app_game_update(g);                            /* Five paused seconds. */
    }
    CHECK(w->tick == tick && w->phase == APP_GAME_PHASE_CRASH);
    app_game_set_pad(g, &p);                           /* START again resumes. */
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
                app_game_jump(g);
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
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
    CHECK(run_to_pine(g, 36.0f, 30 * 60) >= 0);
    const uint32_t score = w->score;
    CHECK(w->airborne);
    app_game_jump(g);                                  /* No double jump. */
    int air = 0;
    while (w->airborne && air < 40) {
        app_game_update(g);
        ++air;
    }
    CHECK(air <= 18);
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    CHECK(w->score == score + 5U && w->boosting);
    app_game_set_touch(g, 7, 240, 300, false);
    app_game_destroy(&g);
    return 0;
}

static int test_land_on_pine_crashes(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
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
        app_game_set_touch(g, 11, 100, 420, true);
        app_game_set_touch(g, 12, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, true);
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
    app_game_pad_t p = pad(APP_GAME_PAD_CONNECTED, 0.0f, false, false);
    p.a_pressed = true;
    app_game_set_pad(g, &p);                           /* Starts the run. */
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    app_game_set_pad(g, &p);                           /* A again: jump. */
    CHECK(w->airborne);
    app_game_destroy(&g);
    return 0;
}

static void start_with_seed(app_game_handle_t *g, uint32_t seed)
{
    app_game_config_t config = CONFIG;
    config.seed = seed;
    app_game_create(&config, g);
    app_game_set_pointer(*g, 240, 420, true);
    app_game_set_pointer(*g, 240, 420, false);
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
    app_game_jump(g);                                  /* In a ramp jump, JUMP spins. */
    CHECK(w->spinning && w->airborne);
    for (int t = 0; t < 9; ++t) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    CHECK(w->spinning && w->spin_angle > 170.0f && w->spin_angle < 190.0f);
    app_game_jump(g);                                  /* Already spinning: no change. */
    for (int t = 0; t < 9; ++t) {
        app_game_set_pointer(g, (int32_t)autopilot_x(w), 300, true);
        app_game_update(g);
    }
    CHECK(!w->spinning && w->spins == 1U && w->airborne);
    CHECK(w->score >= score + 25U && w->popup_life > 0.0f);
    CHECK(w->popup_text[0] == '3' && w->popup_text[3] == '!');
    fly_safely(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    app_game_jump(g);                                  /* Back on the ground: a small jump, no spin. */
    CHECK(w->airborne && !w->spinning && !w->ramp_air);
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
    app_game_jump(g);
    CHECK(w->spinning);
    fly_safely(g);
    CHECK(w->phase == APP_GAME_PHASE_CRASH && w->spins == 0U && w->score == score);
    app_game_destroy(&g);
    return 0;
}

int main(void)
{
    if (test_gates_score() || test_tree_crash_then_over() || test_tilt_and_pause() || test_joystick() ||
            test_reconnect_is_not_a_press() || test_pause_during_crash() || test_jump_over_pine() ||
            test_land_on_pine_crashes() || test_steer_and_jump_two_fingers() || test_pad_a_jumps() ||
            test_ramp_launches_big_jump() || test_ramp_jump_clears_pine() || test_spin_lands_for_bonus() ||
            test_land_mid_spin_crashes()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
