// SPDX-License-Identifier: MIT
#pragma once
#include "../../app_game/include/app_game.h"

/** Draw one Snowline frame from a borrowed world; call between
 * BeginDrawing() and EndDrawing() on the render loop. NULL draws nothing. */
void game_view_draw(const app_game_world_t *world, int width, int height);
