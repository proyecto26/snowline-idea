// SPDX-License-Identifier: MIT
/* Host test for the joystick path into the game: the vendored receiver core
 * (components/pad_rx) fed with packets from several controllers, and
 * pad_input.c turning its slots into model input. No radio, no Engine:
 *   mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror tests/pad_input_test.c \
 *      components/pad_rx/pad_rx_core.c components/app_pad/pad_packet.c \
 *      components/app_game_runtime/pad_input.c components/app_game/app_game.c -lm \
 *      -o build-test/pad_input_test && build-test/pad_input_test */
#include <stdio.h>
#include "../components/app_pad/include/pad_packet.h"
#include "../components/pad_rx/private/pad_rx_core.h"
#include "../components/app_game_runtime/private/pad_input.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)
#define MS 1000

static const uint8_t JOY_A[PAD_RX_MAC_LEN] = {0x02, 0, 0, 0, 0, 0x01};
static const uint8_t JOY_B[PAD_RX_MAC_LEN] = {0x02, 0, 0, 0, 0, 0x02};
static const uint8_t JOY_C[PAD_RX_MAC_LEN] = {0x02, 0, 0, 0, 0, 0x03};

typedef struct {
    pad_rx_core_t core;
    uint16_t seq[3];
    int64_t now;
} rig_t;

static int index_of(const uint8_t *mac)
{
    return mac == JOY_A ? 0 : (mac == JOY_B ? 1 : 2);
}

static void send(rig_t *r, const uint8_t *mac, int16_t x, uint16_t buttons)
{
    const pad_packet_state_t state = {.flags = 0x02, .sequence = ++r->seq[index_of(mac)], .x = x, .buttons = buttons};
    uint8_t packet[PAD_PACKET_SIZE];
    (void)pad_packet_encode(&state, packet, sizeof(packet));
    (void)pad_rx_core_receive(&r->core, mac, packet, sizeof(packet), r->now);
}

/* A fresh A press: released, then pressed, one packet apart. */
static void join(rig_t *r, const uint8_t *mac)
{
    send(r, mac, 0, 0);
    r->now += 33 * MS;
    send(r, mac, 0, PAD_RX_BUTTON_A);
    r->now += 33 * MS;
}

static app_game_inputs_t sample(rig_t *r)
{
    pad_rx_slot_t slots[PAD_RX_MAX_SLOTS];
    pad_rx_core_read(&r->core, r->now, slots);
    app_game_inputs_t in;
    pad_input_from_slots(PAD_RX_WAITING, slots, &in);
    return in;
}

static int test_join_and_map(void)
{
    rig_t r = {.now = 1000 * MS};
    pad_rx_core_set_join_open(&r.core, true, r.now);
    app_game_inputs_t in = sample(&r);
    CHECK(in.radio == APP_GAME_RADIO_LISTENING);
    CHECK(in.pad[0].status == APP_GAME_SLOT_EMPTY && in.pad[1].status == APP_GAME_SLOT_EMPTY);

    /* The first joystick to press A is P1; the join press is not a press. */
    join(&r, JOY_A);
    in = sample(&r);
    CHECK(in.pad[0].status == APP_GAME_SLOT_CONNECTED && !in.pad[0].a_pressed);
    CHECK(in.pad[1].status == APP_GAME_SLOT_EMPTY);
    join(&r, JOY_B);
    in = sample(&r);
    CHECK(in.pad[1].status == APP_GAME_SLOT_CONNECTED && !in.pad[1].a_pressed);

    /* Both full: a third joystick is ignored. */
    join(&r, JOY_C);
    CHECK(pad_rx_core_player_of(&r.core, JOY_C) == 0);

    /* Stick and presses of each slot land in its own pad. */
    send(&r, JOY_A, 0, 0);
    send(&r, JOY_B, 0, 0);
    r.now += 33 * MS;
    send(&r, JOY_A, -32767, PAD_RX_BUTTON_START);
    send(&r, JOY_B, 16384, PAD_RX_BUTTON_A);
    in = sample(&r);
    CHECK(in.pad[0].x < -0.99f && in.pad[0].start_pressed && !in.pad[0].a_pressed);
    CHECK(in.pad[1].x > 0.49f && in.pad[1].x < 0.51f && in.pad[1].a_pressed && !in.pad[1].start_pressed);
    in = sample(&r);
    CHECK(!in.pad[0].start_pressed && !in.pad[1].a_pressed);   /* Reported once. */

    /* P2 goes silent: reserved, neutral input, P1 unaffected. */
    for (int i = 0; i < 10; ++i) {
        r.now += 33 * MS;
        send(&r, JOY_A, 0, 0);
    }
    in = sample(&r);
    CHECK(in.pad[0].status == APP_GAME_SLOT_CONNECTED);
    CHECK(in.pad[1].status == APP_GAME_SLOT_RESERVED && in.pad[1].x == 0.0f && !in.pad[1].a_pressed);
    return 0;
}

/* Ported from the single-controller receiver: START still held when the link
 * comes back is not a new press. */
static int test_reconnect_is_not_a_press(void)
{
    rig_t r = {.now = 1000 * MS};
    pad_rx_core_set_join_open(&r.core, true, r.now);
    join(&r, JOY_A);
    send(&r, JOY_A, 0, PAD_RX_BUTTON_START);
    app_game_inputs_t in = sample(&r);
    CHECK(in.pad[0].start_pressed);
    r.now += 400 * MS;                                   /* Link drops, START held. */
    in = sample(&r);
    CHECK(in.pad[0].status == APP_GAME_SLOT_RESERVED);
    send(&r, JOY_A, 0, PAD_RX_BUTTON_START);
    in = sample(&r);
    CHECK(in.pad[0].status == APP_GAME_SLOT_CONNECTED && !in.pad[0].start_pressed);
    return 0;
}

/* Two joysticks through the receiver core into the model: P1's A starts,
 * P2's A jumps, P1's stick steers, and joining closes during the run. */
static int test_tandem_end_to_end(void)
{
    rig_t r = {.now = 1000 * MS};
    app_game_handle_t g = NULL;
    const app_game_config_t config = {480, 480, 30, 0x534E4F57U};
    CHECK(app_game_create(&config, &g) == APP_GAME_OK);
    const app_game_world_t *w = app_game_world(g);
    app_game_set_pad_enabled(g, true);
    app_game_set_tilt(g, 0.0f, 0.0f);
    app_game_inputs_t in;
#define GAME_TICK() do { \
        pad_rx_core_set_join_open(&r.core, pad_input_join_open(w), r.now); \
        in = sample(&r); app_game_set_inputs(g, &in); app_game_update(g); r.now += 33 * MS; \
    } while (0)
    GAME_TICK();
    join(&r, JOY_A);
    join(&r, JOY_B);
    GAME_TICK();
    CHECK(w->phase == APP_GAME_PHASE_MENU);            /* Joining presses don't start. */
    CHECK(w->slot[0] == APP_GAME_SLOT_CONNECTED && w->slot[1] == APP_GAME_SLOT_CONNECTED);
    send(&r, JOY_A, 0, 0);
    send(&r, JOY_B, 0, 0);
    GAME_TICK();
    send(&r, JOY_A, 0, PAD_RX_BUTTON_A);
    send(&r, JOY_B, 0, 0);
    GAME_TICK();
    CHECK(w->phase == APP_GAME_PHASE_PLAY && !w->airborne);
    join(&r, JOY_C);                                   /* Joining is closed during the run. */
    CHECK(pad_rx_core_player_of(&r.core, JOY_C) == 0);
    const float x = w->skier.x;
    for (int i = 0; i < 15; ++i) {
        send(&r, JOY_A, 32767, 0);
        send(&r, JOY_B, 0, i == 14 ? PAD_RX_BUTTON_A : 0);
        GAME_TICK();
    }
    CHECK(w->skier.x > x + 40.0f && w->airborne && w->jumps == 1U);
#undef GAME_TICK
    app_game_destroy(&g);
    return 0;
}

/* Radio states map one to one; joining is open while a card is up. */
static int test_radio_and_join_window(void)
{
    const pad_rx_slot_t none[PAD_RX_MAX_SLOTS] = {{0}};
    app_game_inputs_t in;
    pad_input_from_slots(PAD_RX_OFF, none, &in);
    CHECK(in.radio == APP_GAME_RADIO_OFF);
    pad_input_from_slots(PAD_RX_STARTING, none, &in);
    CHECK(in.radio == APP_GAME_RADIO_STARTING);
    pad_input_from_slots(PAD_RX_NO_RADIO, none, &in);
    CHECK(in.radio == APP_GAME_RADIO_NO_RADIO);

    app_game_world_t w = {.phase = APP_GAME_PHASE_MENU};
    CHECK(pad_input_join_open(&w));
    w.phase = APP_GAME_PHASE_OVER;
    CHECK(pad_input_join_open(&w));
    w.phase = APP_GAME_PHASE_PLAY;
    CHECK(!pad_input_join_open(&w));
    w.phase = APP_GAME_PHASE_CRASH;
    CHECK(!pad_input_join_open(&w));
    w.paused = true;
    CHECK(pad_input_join_open(&w));
    return 0;
}

int main(void)
{
    if (test_join_and_map() || test_reconnect_is_not_a_press() || test_tandem_end_to_end() ||
            test_radio_and_join_window()) {
        return 1;
    }
    printf("ok\n");
    return 0;
}
