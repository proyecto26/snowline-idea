// SPDX-License-Identifier: MIT
/* Receiver sample -> model input. Kept apart from the Engine adapter so
 * tests/pad_input_test.c can run it on the Host with the vendored core. */
#include <string.h>
#include "private/pad_input.h"

_Static_assert(PAD_RX_MAX_SLOTS == APP_GAME_MAX_PADS, "one model slot per receiver slot");

static app_game_radio_t radio_state(pad_rx_radio_t radio)
{
    switch (radio) {
    case PAD_RX_STARTING: return APP_GAME_RADIO_STARTING;
    case PAD_RX_WAITING: return APP_GAME_RADIO_LISTENING;
    case PAD_RX_NO_RADIO: return APP_GAME_RADIO_NO_RADIO;
    case PAD_RX_OFF:
    default: return APP_GAME_RADIO_OFF;
    }
}

static app_game_slot_status_t slot_state(pad_rx_slot_status_t status)
{
    switch (status) {
    case PAD_RX_SLOT_CONNECTED: return APP_GAME_SLOT_CONNECTED;
    case PAD_RX_SLOT_RESERVED: return APP_GAME_SLOT_RESERVED;
    case PAD_RX_SLOT_EMPTY:
    default: return APP_GAME_SLOT_EMPTY;
    }
}

void pad_input_from_slots(pad_rx_radio_t radio, const pad_rx_slot_t slots[PAD_RX_MAX_SLOTS],
                          app_game_inputs_t *out)
{
    memset(out, 0, sizeof(*out));
    out->radio = radio_state(radio);
    for (int i = 0; i < PAD_RX_MAX_SLOTS; ++i) {
        const pad_rx_slot_t *s = &slots[i];
        app_game_pad_t *p = &out->pad[i];
        p->status = slot_state(s->status);
        if (p->status != APP_GAME_SLOT_CONNECTED) {
            continue;                    /* Silent or empty: neutral input. */
        }
        p->x = (float)s->x / 32767.0f;
        p->a_pressed = (s->pressed & PAD_RX_BUTTON_A) != 0U;
        p->start_pressed = (s->pressed & PAD_RX_BUTTON_START) != 0U;
    }
}

bool pad_input_join_open(const app_game_world_t *world)
{
    return world->paused || world->phase == APP_GAME_PHASE_MENU || world->phase == APP_GAME_PHASE_OVER;
}
