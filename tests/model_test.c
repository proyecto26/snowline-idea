// SPDX-License-Identifier: MIT
/* Host test for the Snowline rules, no Engine or display needed:
 *   mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
 *      tests/model_test.c components/app_game/app_game.c -lm -o build-test/model_test && build-test/model_test */
#include <math.h>
#include <stdio.h>
#include "app_game.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static const app_game_config_t CONFIG = {480, 480, 30, 0x534E4F57U};

/* Aim for the next gate's centre, sidestepping trees just below the skier. */
static float autopilot_x(const app_game_world_t *w)
{
    float target = w->skier.x, best_y = 1e9f;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        if (it->alive && it->kind == APP_GAME_ITEM_GATE && !it->passed &&
                it->pos.y > w->skier.y && it->pos.y < best_y) {
            best_y = it->pos.y;
            target = it->pos.x + APP_GAME_GATE_WIDTH * 0.5f;
        }
    }
    /* Repeat: stepping around one tree can land on another. */
    for (int pass = 0; pass < 4; ++pass)
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        if (it->alive && it->kind == APP_GAME_ITEM_TREE && it->pos.y > w->skier.y &&
                it->pos.y - w->skier.y < 110.0f && fabsf(it->pos.x - target) < 26.0f) {
            target = it->pos.x + (target >= it->pos.x ? 34.0f : -34.0f);
        }
    }
    return target;
}

static int test_gates_score(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    app_game_set_pointer(g, 240, 300, true);
    app_game_set_pointer(g, 240, 300, false);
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
    CHECK(w->scroll_speed > 120.0f);
    app_game_destroy(&g);
    return 0;
}

static int test_tree_crash_then_over(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    app_game_set_pointer(g, 240, 300, true);
    app_game_set_pointer(g, 240, 300, false);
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
    app_game_set_pointer(g, 240, 300, true);
    CHECK(w->phase == APP_GAME_PHASE_PLAY);
    app_game_destroy(&g);
    return 0;
}

int main(void)
{
    if (test_gates_score() || test_tree_crash_then_over()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
