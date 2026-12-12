// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include "../../app_game/include/app_game.h"
#include "../../pad_rx/include/pad_rx.h"

/** Translate one receiver sample (radio state and both slots) into the
 * model's per-tick joystick input. Pure: no radio, no Engine. */
void pad_input_from_slots(pad_rx_radio_t radio, const pad_rx_slot_t slots[PAD_RX_MAX_SLOTS],
                          app_game_inputs_t *out);

/** Joining is open while a card is up: the title, the pause menu and the
 * game over card. It is closed during play and the crash. */
bool pad_input_join_open(const app_game_world_t *world);
