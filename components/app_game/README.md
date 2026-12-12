# app_game

Owns the Snowline rules: phases, skier steering, the scrolling slope (trees,
snow bumps and gates), gate scoring, crashes and ski tracks. It is pure C with no
Engine, RTOS, display or other application dependency. The private instance is
defined only in `app_game.c`; `include/app_game.h` exports an opaque handle,
configuration values and a read-only world view for rendering.

```c
app_game_handle_t game = NULL;
const app_game_config_t config = {480, 480, 30, 0x534E4F57U}; /* px, px, Hz, seed */
if (app_game_create(&config, &game) == APP_GAME_OK) {
    app_game_set_pointer(game, 240, 300, true);  /* press on the title starts a run */
    app_game_update(game);                       /* one fixed tick */
    const app_game_world_t *world = app_game_world(game);
    (void)world;                                 /* draw from it, never write */
    app_game_destroy(&game);
}
```

The creator owns the handle and serializes every call on one loop. Config is
copied; the world pointer is borrowed and stays valid until destroy, but its
contents change on every mutating call. Calls are synchronous with no locks or
waits; only create/destroy use the allocator, and every pool (items, trail) is
fixed size. The RNG is xorshift32 seeded from config, so identical seeds and
inputs replay identically. The best score lives only in memory.

Units: positions in pixels, speeds in pixels per second, timers in milliseconds
derived from `tick_hz`. Ticks wrap modulo 2^32.

Rules summary: the skier's feet stay at y = 150 while the slope scrolls up at
120 px/s, plus 3 px/s per gate up to 240 px/s. The skier heads for the last
touched x at 3 px/s per pixel of distance. Objects spawn every 250..330 ms
(2 trees : 1 bump); every 20th object is a 96 px wide gate, which also clears
trees from its opening. Passing between the flags scores 10. A tree ends the run;
the slope brakes to a stop in 0.6 s and the game-over card follows after 3 s.

`tests/model_test.c` checks scoring with an autopilot and the crash flow:

```sh
mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/model_test.c components/app_game/app_game.c -lm -o build-test/model_test && build-test/model_test
```
