// SPDX-License-Identifier: MIT
/* White-box host test for the avalanche chase and the surf rescue. It builds
 * the rules into this file so each case can place pines and set timers
 * exactly; compile it on its own:
 *   cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
 *      tests/avalanche_test.c -lm -o build-test/avalanche_test && build-test/avalanche_test */
#include "../components/app_game/app_game.c"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static const app_game_config_t CONFIG = {480, 480, 30, 0x534E4F57U};
enum { HZ = 30 };

/* A run on an empty slope: nothing spawns unless a case places it. */
static app_game_handle_t empty_run(void)
{
    app_game_handle_t g = NULL;
    app_game_create(&CONFIG, &g);
    app_game_set_pointer(g, 240, 420, true);
    app_game_set_pointer(g, 240, 420, false);
    resolve_presses(g);                  /* Start now, before a case sets anything up. */
    return g;
}

/* Presses act at the start of a tick; these cases act on them right away. */
static void press_jump(app_game_handle_t g)
{
    app_game_jump(g);
    resolve_presses(g);
}

static void tick(app_game_handle_t g)
{
    g->spawn_timer_ms = 1000000;
    app_game_update(g);
}

/* Keep a boost going so the front is held off. */
static void boosted_tick(app_game_handle_t g)
{
    g->boost_ticks = BOOST_TICKS;
    g->world.boosting = true;
    tick(g);
}

static app_game_item_t *place(app_game_handle_t g, app_game_item_kind_t kind, float x, float y)
{
    app_game_item_t *item = free_item(g);
    place_item(item, kind, x, y);
    return item;
}

/* Run to the start of the next chase, holding a boost; returns the ticks taken. */
static int until_chase(app_game_handle_t g, int limit)
{
    int t = 0;
    while (g->world.avalanche != APP_GAME_AVALANCHE_CHASE && t < limit) {
        boosted_tick(g);
        ++t;
    }
    return t;
}

static int test_first_avalanche_and_gaps(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    int t = 0;
    while (w->avalanche == APP_GAME_AVALANCHE_NONE && t < 2000) {
        tick(g);
        ++t;
    }
    CHECK(t == 38 * HZ && w->avalanche == APP_GAME_AVALANCHE_WARNING);   /* Banner 2 s ahead. */
    t += until_chase(g, 2000);
    CHECK(t == 40 * HZ && w->avalanches == 1U && w->avalanche_y == AVAL_START_Y);
    /* Outrun each chase with a boost held; the next front starts 35 s, 32 s,
     * 29 s, 26 s, 23 s, then 20 s after the previous one ended. */
    const int gaps[] = {35, 32, 29, 26, 23, 20, 20};
    for (int n = 0; n < 7; ++n) {
        int chase = 0;
        while (w->avalanche == APP_GAME_AVALANCHE_CHASE && chase < 2000) {
            boosted_tick(g);
            ++chase;
        }
        CHECK(chase == 20 * HZ && w->avalanche == APP_GAME_AVALANCHE_RECEDING);
        const int gap = until_chase(g, 3000);
        printf("avalanche %d: outran after %d ticks, next front %d ticks later\n", n + 1, chase, gap);
        CHECK(gap == gaps[n] * HZ && w->avalanches == (uint32_t)n + 2U);
    }
    app_game_destroy(&g);
    return 0;
}

static int test_outran_bonus_and_recede(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    const uint32_t score = w->score;
    while (w->avalanche == APP_GAME_AVALANCHE_CHASE) {
        boosted_tick(g);
    }
    CHECK(w->score == score + 25U && w->headline_life > 0.0f && strcmp(w->headline, "OUTRAN IT!") == 0);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && w->avalanche == APP_GAME_AVALANCHE_RECEDING);
    const float y = w->avalanche_y;
    tick(g);
    CHECK(w->avalanche_y < y);                         /* Rolling back up. */
    for (int i = 0; i < HZ * 2; ++i) {
        tick(g);
    }
    CHECK(w->avalanche == APP_GAME_AVALANCHE_NONE);    /* Off the top. */
    app_game_destroy(&g);
    return 0;
}

/* No boosts: the first front closes 10 px/s from y 60 and buries the skier. */
static int test_burial_ends_run(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    g->boost_ticks = 0;
    w = app_game_world(g);
    g->world.boosting = false;
    int t = 0;
    while (w->phase == APP_GAME_PHASE_PLAY && t < 30 * HZ) {
        tick(g);
        ++t;
    }
    printf("buried after %d ticks of chase\n", t);
    CHECK(t > 12 * HZ && t < 14 * HZ);                 /* (186 - 60) px at 10 px/s. */
    CHECK(w->phase == APP_GAME_PHASE_CRASH && w->buried && strcmp(w->headline, "BURIED!") == 0);
    for (int i = 0; i < HZ * 4; ++i) {
        tick(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_OVER && w->buried);
    CHECK(w->avalanche_y > w->skier.y);                /* The snow covers the skier. */
    app_game_destroy(&g);
    return 0;
}

/* Later avalanches close faster: 13 px/s for the second. */
static int test_second_front_is_faster(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    while (w->avalanche == APP_GAME_AVALANCHE_CHASE) {
        boosted_tick(g);
    }
    until_chase(g, 3000);
    g->boost_ticks = 0;
    g->world.boosting = false;
    for (int i = 0; i < HZ; ++i) {
        tick(g);
    }
    CHECK(fabsf(w->avalanche_y - (AVAL_START_Y + 13.0f)) < 0.1f);
    boosted_tick(g);
    CHECK(w->avalanche_y < AVAL_START_Y + 13.0f);      /* Pushed back while boosting. */
    app_game_destroy(&g);
    return 0;
}

/* Burial beats a crash in the same tick: no rescue. */
static int test_burial_beats_crash(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    g->boost_ticks = 0;
    g->world.boosting = false;
    g->world.avalanche_y = w->skier.y - AVAL_REACH - 0.1f;
    place(g, APP_GAME_ITEM_TREE, w->skier.x, w->skier.y + 3.0f);
    tick(g);
    CHECK(w->buried && w->phase == APP_GAME_PHASE_CRASH && w->rescue == APP_GAME_RESCUE_NONE);
    app_game_destroy(&g);
    return 0;
}

/* A crash beats outrunning the front in the same tick: rescue, no bonus. */
static int test_crash_beats_outran(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    g->survive_ticks = 1;
    const uint32_t score = w->score;
    place(g, APP_GAME_ITEM_TREE, w->skier.x, w->skier.y + 3.0f);
    boosted_tick(g);
    CHECK(w->rescue == APP_GAME_RESCUE_TUMBLE && w->score == score);
    CHECK(w->avalanche == APP_GAME_AVALANCHE_CHASE && w->phase == APP_GAME_PHASE_PLAY);
    app_game_destroy(&g);
    return 0;
}

/* Crash into a pine during a chase; returns once the tumble has started. */
static void crash_in_chase(app_game_handle_t g)
{
    const app_game_world_t *w = app_game_world(g);
    place(g, APP_GAME_ITEM_TREE, w->skier.x, w->skier.y + 3.0f);
    tick(g);
}

static int test_surf_rescue(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    for (int i = 0; i < HZ * 3; ++i) {
        tick(g);                                       /* Front at about y 90. */
    }
    const uint32_t score = w->score;
    crash_in_chase(g);
    CHECK(w->rescue == APP_GAME_RESCUE_TUMBLE && w->phase == APP_GAME_PHASE_PLAY);
    press_jump(g);                                  /* Too early: still tumbling. */
    CHECK(w->rescue == APP_GAME_RESCUE_TUMBLE && !w->airborne);
    int t = 0;                                         /* Ticks after the crash tick. */
    while (w->rescue == APP_GAME_RESCUE_TUMBLE && t < 100) {
        tick(g);
        ++t;
    }
    CHECK(t == HZ && w->rescue == APP_GAME_RESCUE_WAVE);   /* 1 s of tumbling. */
    CHECK(w->avalanche_y > w->skier.y - AVAL_REACH);       /* Lifted onto the wave. */
    for (int i = 0; i < HZ / 2; ++i) {
        tick(g);
    }
    press_jump(g);
    CHECK(w->rescue == APP_GAME_RESCUE_NONE && w->airborne && w->phase == APP_GAME_PHASE_PLAY);
    CHECK(w->avalanche == APP_GAME_AVALANCHE_CHASE && w->score == score);
    CHECK(fabsf(w->avalanche_y - (w->skier.y - AVAL_REACH - RESCUE_PUSHBACK)) < 0.1f);
    while (w->airborne) {
        tick(g);
    }
    /* Once per avalanche: the next crash in this chase ends the run. */
    crash_in_chase(g);
    CHECK(w->phase == APP_GAME_PHASE_CRASH && !w->buried && w->rescue == APP_GAME_RESCUE_NONE);
    app_game_destroy(&g);
    return 0;
}

static int test_rescue_missed_buries(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    crash_in_chase(g);
    int t = 0;
    while (w->phase == APP_GAME_PHASE_PLAY && t < 200) {
        tick(g);
        ++t;
    }
    CHECK(t == 2 * HZ && w->buried && w->phase == APP_GAME_PHASE_CRASH);
    app_game_destroy(&g);
    return 0;
}

/* The rescue comes back with the next avalanche. */
static int test_rescue_once_per_avalanche(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    crash_in_chase(g);
    while (w->rescue != APP_GAME_RESCUE_WAVE) {
        tick(g);
    }
    press_jump(g);
    while (w->avalanche == APP_GAME_AVALANCHE_CHASE) {
        boosted_tick(g);
    }
    CHECK(w->phase == APP_GAME_PHASE_PLAY && w->avalanche == APP_GAME_AVALANCHE_RECEDING);
    until_chase(g, 3000);
    crash_in_chase(g);
    CHECK(w->rescue == APP_GAME_RESCUE_TUMBLE && w->phase == APP_GAME_PHASE_PLAY);
    app_game_destroy(&g);
    return 0;
}

/* Outside a chase, a crash is a crash. */
static int test_warning_crash_is_plain(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    while (w->avalanche != APP_GAME_AVALANCHE_WARNING) {
        tick(g);
    }
    crash_in_chase(g);
    CHECK(w->phase == APP_GAME_PHASE_CRASH && w->rescue == APP_GAME_RESCUE_NONE);
    app_game_destroy(&g);
    return 0;
}

static int test_pause_freezes_and_quit_clears(void)
{
    app_game_handle_t g = empty_run();
    const app_game_world_t *w = app_game_world(g);
    until_chase(g, 2000);
    for (int i = 0; i < HZ; ++i) {
        tick(g);
    }
    const float y = w->avalanche_y;
    const uint32_t left = g->survive_ticks;
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    resolve_presses(g);
    CHECK(w->paused);
    for (int i = 0; i < HZ * 10; ++i) {
        tick(g);
    }
    CHECK(w->avalanche_y == y && g->survive_ticks == left && w->avalanche == APP_GAME_AVALANCHE_CHASE);
    app_game_set_pointer(g, 240, APP_GAME_MENU_QUIT_Y + 10, true);
    app_game_set_pointer(g, 240, APP_GAME_MENU_QUIT_Y + 10, false);
    resolve_presses(g);
    CHECK(w->phase == APP_GAME_PHASE_MENU && w->avalanche == APP_GAME_AVALANCHE_NONE && w->avalanche_y == 0.0f);
    app_game_set_pointer(g, 240, 420, true);           /* A new run counts 40 s again. */
    app_game_set_pointer(g, 240, 420, false);
    resolve_presses(g);
    CHECK(w->avalanches == 0U && g->aval_ticks == 40U * HZ);
    app_game_destroy(&g);
    return 0;
}

int main(void)
{
    if (test_first_avalanche_and_gaps() || test_outran_bonus_and_recede() || test_burial_ends_run() ||
            test_second_front_is_faster() || test_burial_beats_crash() || test_crash_beats_outran() ||
            test_surf_rescue() || test_rescue_missed_buries() || test_rescue_once_per_avalanche() ||
            test_warning_crash_is_plain() || test_pause_freezes_and_quit_clears()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
