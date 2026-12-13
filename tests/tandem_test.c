// SPDX-License-Identifier: MIT
/* Host test for two joysticks in tandem (P1 steers, P2 jumps) and for the
 * per-tick input rules shared by touch and joysticks:
 *   mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
 *      tests/tandem_test.c components/app_game/app_game.c -lm -o build-test/tandem_test && build-test/tandem_test
 * P2 spinning off a ramp is in model_test.c, next to the ramp helpers. */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include "app_game.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static const app_game_config_t CONFIG = {480, 480, 30, 0x534E4F57U};
enum { HZ = 30, FALLBACK_TICKS = APP_GAME_ROLE_FALLBACK_MS * HZ / 1000 };

static const app_game_pad_t IDLE = {APP_GAME_SLOT_CONNECTED, 0.0f, false, false};
static const app_game_pad_t PRESS_A = {APP_GAME_SLOT_CONNECTED, 0.0f, true, false};
static const app_game_pad_t PRESS_START = {APP_GAME_SLOT_CONNECTED, 0.0f, false, true};
static const app_game_pad_t SILENT = {APP_GAME_SLOT_RESERVED, 0.0f, false, false};
static const app_game_pad_t NOBODY = {APP_GAME_SLOT_EMPTY, 0.0f, false, false};

static app_game_pad_t stick(float x)
{
    return (app_game_pad_t) {APP_GAME_SLOT_CONNECTED, x, false, false};
}

/* One receiver sample and the tick that acts on it. */
static void tick(app_game_handle_t g, app_game_pad_t p1, app_game_pad_t p2)
{
    const app_game_inputs_t in = {APP_GAME_RADIO_LISTENING, {p1, p2}};
    app_game_set_inputs(g, &in);
    app_game_update(g);
}

static void ticks(app_game_handle_t g, int n, app_game_pad_t p1, app_game_pad_t p2)
{
    for (int i = 0; i < n; ++i) {
        tick(g, p1, p2);
    }
}

/* PAD on, tilt level, both joysticks in, and a run started with P1's A. */
static app_game_handle_t tandem_run(void)
{
    app_game_handle_t g = NULL;
    app_game_create(&CONFIG, &g);
    app_game_set_pad_enabled(g, true);
    app_game_set_tilt(g, 0.0f, 0.0f);
    tick(g, IDLE, IDLE);
    tick(g, PRESS_A, IDLE);
    return g;
}

/* Let a small jump land. */
static void land(app_game_handle_t g, app_game_pad_t p1, app_game_pad_t p2)
{
    const app_game_world_t *w = app_game_world(g);
    for (int i = 0; i < 2 * HZ && w->airborne; ++i) {
        tick(g, p1, p2);
    }
}

static int test_tandem_roles(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne && w->jumps == 0U);
    CHECK(w->role[0] == APP_GAME_ROLE_STEER && w->role[1] == APP_GAME_ROLE_JUMP);

    tick(g, PRESS_A, IDLE);                            /* P1's A doesn't jump: that's P2's. */
    CHECK(!w->airborne && w->jumps == 0U);
    const float x = w->skier.x;
    ticks(g, 15, IDLE, stick(1.0f));                   /* P2's stick doesn't steer. */
    CHECK(fabsf(w->skier.x - x) < 1.0f);
    ticks(g, 15, stick(1.0f), IDLE);                   /* P1's does. */
    CHECK(w->skier.x > x + 40.0f);
    tick(g, IDLE, PRESS_A);                            /* P2's A jumps. */
    CHECK(w->airborne && w->jumps == 1U);
    app_game_destroy(&g);
    return 0;
}

/* P1 alone: A starts without jumping, then jumps; START pauses; A resumes. */
static int test_solo_unchanged(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    tick(g, IDLE, NOBODY);
    CHECK(w->role[0] == (APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP) && w->role[1] == 0);
    tick(g, PRESS_A, NOBODY);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    tick(g, PRESS_A, NOBODY);
    CHECK(w->airborne && w->jumps == 1U);
    land(g, IDLE, NOBODY);
    tick(g, PRESS_START, NOBODY);
    CHECK(w->paused);
    tick(g, PRESS_A, NOBODY);
    CHECK(!w->paused && !w->airborne && w->jumps == 1U);
    app_game_destroy(&g);
    return 0;
}

/* P2 drops: P2 keeps the jump for 1 s, then P1's A jumps until P2 is back. */
static int test_p2_drop_and_return(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    ticks(g, FALLBACK_TICKS - 1, IDLE, SILENT);
    tick(g, PRESS_A, SILENT);                          /* Exactly 1 s: still P2's role. */
    CHECK(w->slot[1] == APP_GAME_SLOT_RESERVED && w->role[1] == APP_GAME_ROLE_JUMP);
    CHECK(!w->airborne && w->jumps == 0U);
    tick(g, PRESS_A, SILENT);                          /* More than 1 s: P1 jumps. */
    CHECK(w->role[0] == (APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP) && w->role[1] == 0);
    CHECK(w->airborne && w->jumps == 1U);
    land(g, IDLE, SILENT);

    tick(g, IDLE, IDLE);                               /* P2 is back: the jump is P2's again. */
    CHECK(w->role[0] == APP_GAME_ROLE_STEER && w->role[1] == APP_GAME_ROLE_JUMP);
    tick(g, PRESS_A, IDLE);
    CHECK(!w->airborne && w->jumps == 1U);
    tick(g, IDLE, PRESS_A);
    CHECK(w->airborne && w->jumps == 2U);
    land(g, IDLE, IDLE);

    tick(g, PRESS_A, NOBODY);                          /* P2 left with SELECT: P1 jumps at once. */
    CHECK(w->airborne && w->jumps == 3U);
    app_game_destroy(&g);
    return 0;
}

/* P1 drops: after 1 s P2's stick steers (and P2 still jumps) until P1 is back. */
static int test_p1_drop_p2_steers(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    float x = w->skier.x;
    ticks(g, FALLBACK_TICKS, SILENT, stick(1.0f));     /* Within 1 s P2's stick does nothing. */
    CHECK(w->role[1] == APP_GAME_ROLE_JUMP && fabsf(w->skier.x - x) < 1.0f);
    ticks(g, 15, SILENT, stick(1.0f));
    CHECK(w->role[0] == 0 && w->role[1] == (APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP));
    CHECK(w->skier.x > x + 40.0f);
    tick(g, SILENT, PRESS_A);
    CHECK(w->airborne);
    land(g, SILENT, IDLE);

    x = w->skier.x;                                    /* P1 back and steering left beats P2's right. */
    ticks(g, 20, stick(-1.0f), stick(1.0f));
    CHECK(w->role[0] == APP_GAME_ROLE_STEER && w->role[1] == APP_GAME_ROLE_JUMP);
    CHECK(w->skier.x < x - 40.0f);
    app_game_destroy(&g);
    return 0;
}

/* START from both joysticks in one tick, or with the pause button, toggles once. */
static int test_simultaneous_start(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    tick(g, PRESS_START, PRESS_START);
    CHECK(w->paused);
    tick(g, PRESS_START, PRESS_START);
    CHECK(!w->paused);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, true);
    app_game_set_pointer(g, APP_GAME_PAUSE_BUTTON_X + 10, APP_GAME_PAUSE_BUTTON_Y + 10, false);
    tick(g, PRESS_START, IDLE);
    CHECK(w->paused);
    tick(g, IDLE, PRESS_START);                        /* START from P2 resumes too. */
    CHECK(!w->paused);
    app_game_destroy(&g);
    return 0;
}

/* A touch JUMP and P2's A in the same tick are one JUMP action. */
static int test_touch_jump_and_pad_a(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    app_game_set_touch(g, 5, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, true);
    tick(g, IDLE, PRESS_A);
    CHECK(w->airborne && w->jumps == 1U);
    app_game_set_touch(g, 5, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, false);
    app_game_jump(g);                                  /* Space too, all in one tick. */
    app_game_set_touch(g, 6, APP_GAME_JUMP_BUTTON_X, APP_GAME_JUMP_BUTTON_Y, true);
    tick(g, IDLE, PRESS_A);
    CHECK(w->jumps == 1U);                             /* Already in the air: nothing more. */
    app_game_destroy(&g);
    return 0;
}

/* Starting and resuming use the press up: no jump in the same tick. */
static int test_a_starts_without_jumping(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    tick(g, IDLE, IDLE);
    app_game_set_pointer(g, 240, 420, true);           /* A tap and P2's A start the same run. */
    app_game_set_pointer(g, 240, 420, false);
    tick(g, IDLE, PRESS_A);
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne && w->jumps == 0U);
    tick(g, PRESS_START, IDLE);
    CHECK(w->paused);
    tick(g, PRESS_A, PRESS_A);                         /* Both A: resume, no jump. */
    CHECK(!w->paused && !w->airborne);
    tick(g, PRESS_START, IDLE);
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, true);
    tick(g, IDLE, PRESS_A);                            /* RESUME and P2's A: one resume. */
    app_game_set_pointer(g, 240, APP_GAME_MENU_RESUME_Y + 10, false);
    CHECK(!w->paused && !w->airborne && w->jumps == 0U);
    app_game_destroy(&g);
    return 0;
}

/* A joystick used only for buttons never takes steering from touch or tilt. */
static int test_button_only_leaves_steering(void)
{
    app_game_handle_t g = tandem_run();
    const app_game_world_t *w = app_game_world(g);
    float x = w->skier.x;
    app_game_set_tilt(g, -0.45f, 0.0f);                /* Mirrored: tilt steers right. */
    for (int i = 0; i < 15; ++i) {
        tick(g, i % 3 ? IDLE : PRESS_A, i % 4 ? IDLE : PRESS_A);
    }
    CHECK(w->skier.x > x + 40.0f);                     /* Neither stick moved: tilt still steers. */

    x = w->skier.x;                                    /* A finger steers while both press buttons. */
    for (int i = 0; i < 30; ++i) {
        app_game_set_pointer(g, 100, 420, true);
        tick(g, i % 3 ? IDLE : PRESS_A, IDLE);
    }
    CHECK(w->skier.x < 140.0f);
    app_game_set_pointer(g, 100, 420, false);

    x = w->skier.x;                                    /* Once P1's stick moves, it steers over tilt. */
    ticks(g, 2, stick(-1.0f), IDLE);
    ticks(g, 15, IDLE, IDLE);
    CHECK(w->skier.x <= x + 1.0f);
    app_game_destroy(&g);
    return 0;
}

/* The cards confirm a join for 2.5 s; a reconnect is not a join. */
static int test_join_confirmation(void)
{
    app_game_handle_t g = NULL;
    CHECK(app_game_create(&CONFIG, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    tick(g, IDLE, NOBODY);
    CHECK(w->joined[0] > 0U && w->joined[1] == 0U);
    ticks(g, HZ * 5 / 2, IDLE, NOBODY);
    CHECK(w->joined[0] == 0U);
    tick(g, IDLE, IDLE);
    CHECK(w->joined[1] > 0U);
    ticks(g, HZ * 5 / 2, IDLE, SILENT);
    tick(g, IDLE, IDLE);                               /* Back from a reboot: no new confirmation. */
    CHECK(w->joined[1] == 0U);
    app_game_destroy(&g);
    return 0;
}

int main(void)
{
    if (test_tandem_roles() || test_solo_unchanged() || test_p2_drop_and_return() || test_p1_drop_p2_steers() ||
            test_simultaneous_start() || test_touch_jump_and_pad_a() || test_a_starts_without_jumping() ||
            test_button_only_leaves_steering() || test_join_confirmation()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
