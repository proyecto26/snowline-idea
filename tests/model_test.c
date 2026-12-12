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

static bool is_obstacle(const app_game_item_t *it)
{
    return it->alive && it->kind == APP_GAME_ITEM_TREE;
}

/* Aim for the next gate's centre through a lane free of obstacles: a lane is
 * unsafe if something is near it ahead, or if reaching it cuts across
 * something about to reach the skier. */
static float autopilot_x(const app_game_world_t *w)
{
    float goal = w->skier.x, best_y = 1e9f;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        if (it->alive && it->kind == APP_GAME_ITEM_GATE && !it->passed &&
                it->pos.y > w->skier.y && it->pos.y < best_y) {
            best_y = it->pos.y;
            goal = it->pos.x + APP_GAME_GATE_WIDTH * 0.5f;
        }
    }
    float target = w->skier.x, best_cost = 1e9f;
    for (float x = 24.0f; x <= 456.0f; x += 4.0f) {
        float cost = fabsf(x - goal) + 0.5f * fabsf(x - w->skier.x);
        const float lo = fminf(w->skier.x, x) - 14.0f, hi = fmaxf(w->skier.x, x) + 14.0f;
        for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
            const app_game_item_t *it = &w->items[i];
            const float dy = it->pos.y - w->skier.y;
            if (!is_obstacle(it) || dy < -12.0f || dy > 150.0f) {
                continue;
            }
            if (fabsf(it->pos.x - x) < 24.0f || (dy < 40.0f && it->pos.x > lo && it->pos.x < hi)) {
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

static const app_game_item_t *next_tree(const app_game_world_t *w, float min_dy)
{
    const app_game_item_t *best = NULL;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        if (it->alive && it->kind == APP_GAME_ITEM_TREE && !it->passed && it->pos.y - w->skier.y > min_dy &&
                (!best || it->pos.y < best->pos.y)) {
            best = it;
        }
    }
    return best;
}

/* Chase the next pine and jump `lead` px before it reaches the skier. */
static int run_to_pine(app_game_handle_t g, float lead, int max_ticks)
{
    const app_game_world_t *w = app_game_world(g);
    for (int t = 0; t < max_ticks && w->phase == APP_GAME_PHASE_PLAY; ++t) {
        const app_game_item_t *tree = next_tree(w, lead - 6.0f);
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

int main(void)
{
    if (test_gates_score() || test_tree_crash_then_over() || test_tilt_and_pause() || test_joystick() ||
            test_reconnect_is_not_a_press() || test_pause_during_crash() || test_jump_over_pine() ||
            test_land_on_pine_crashes() || test_steer_and_jump_two_fingers() || test_pad_a_jumps()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
