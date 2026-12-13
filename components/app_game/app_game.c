// SPDX-License-Identifier: MIT
/* Snowline rules: the slope scrolls up past a skier held in the upper part
 * of the screen. Trees and other skiers end the run, dogs trip you up, ramps
 * launch big jumps, and passing between the two flags of a gate scores. Every
 * so often an avalanche chases the skier down. Pure C, no rendering. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "include/app_game.h"

/* Layout, in pixels. */
#define SKIER_Y              200.0f  /* Low enough to read the skier, clear of the HUD and JUMP. */
#define SKIER_MIN_X          16.0f
#define SPAWN_MARGIN_Y       24.0f   /* New objects start below the bottom edge. */
#define GATE_EDGE_MARGIN     16.0f
#define GATE_CLEAR_Y         56.0f   /* Trees this close to a new gate are removed. */
#define DESPAWN_Y            (-40.0f)

/* Motion, in pixels per second. */
#define START_SCROLL         160.0f
#define MAX_SCROLL           300.0f
#define SCROLL_STEP          3.0f    /* Added after every gate. */
#define STEER_GAIN           3.0f    /* Lateral speed per pixel of distance, 1/s. */
#define SKIER_MAX_SPEED      360.0f
#define LEAN_SPEED           20.0f   /* Slower than this skis straight. */

/* Tilt steering: accelerometer offset from the neutral grip, in g. Sensor X is
 * mirrored relative to the screen on the ESP-Mosaico. */
#define TILT_SIGN_X          (-1.0f)
#define TILT_DEADZONE_G      0.05f
#define TILT_FULL_G          0.35f   /* About 20 degrees reaches full speed. */
#define TILT_RESPONSE        8.0f    /* Velocity tracking rate, 1/s. */
#define PAD_DEADZONE         0.05f   /* The joystick applies its own; this trims noise. */
#define JOIN_CONFIRM_MS      2500    /* How long the cards say who just joined. */

/* Spawning, in milliseconds. */
#define SPAWN_MIN_MS         250
#define SPAWN_MAX_MS         330
#define SPAWN_FLOOR_MS       90
#define SPAWN_STEP_MS        6
#define GATE_EVERY           20      /* Objects between gates. */
#define SPAWN_ROLL           48U     /* Each slot rolls 0..47 to pick what appears. */
#define TREE_ROLLS           32U     /* Two thirds of the slots are pines. */
#define RAMP_ROLLS           3U      /* One ramp in 16 slots. */
#define SKIER_ROLLS          3U      /* One other skier in 16 slots. */
#define DOG_ROLLS            2U      /* One dog in 24 slots; the rest is open snow. */
#define GATE_KEEP_Y          80.0f   /* No skier or dog starts this close to a gate. */
#define GATE_KEEP_SLOTS      3U      /* Nor in the last slots before a gate is due. */
#define GATE_PAUSE_MS        500     /* Extra gap after a gate. */

/* Hit boxes, half extents around each anchor. */
#define SKIER_HALF_W         6.0f
#define SKIER_HALF_H         5.0f
#define TREE_HALF_W          5.0f
#define TREE_HALF_H          4.0f
#define GATE_INSET           4.0f    /* Passing must clear the poles by this much. */
#define RAMP_HALF_W          20.0f   /* The skier's feet must cross the lip within this. */
#define GATE_CLEAR_X         24.0f   /* Objects this close to a new gate's span are removed. */
#define NPC_HALF_W           6.0f
#define NPC_HALF_H           5.0f
#define DOG_HALF_W           9.0f
#define DOG_HALF_H           4.0f
#define CLEAR_X              16.0f   /* Anything counts as jumped within this many px. */

#define GATE_POINTS          10U
#define CRASH_MS             3000
#define CRASH_BRAKE_MS       600     /* The slope slows to a stop over this time. */
#define SKIS_SPIN_DEG_S      540.0f
#define POPUP_LIFETIME_S     0.8f
#define HEADLINE_LIFETIME_S  1.5f

/* Jumps: airborne time, arc height, the pine bonus and its speed boost. */
#define JUMP_TICKS           18      /* 0.6 s at 30 Hz. */
#define JUMP_HEIGHT          22.0f
#define PINE_POINTS          5U
#define PINE_CLEAR_X         16.0f   /* Pine counts as jumped within this many px. */
#define BOOST_TICKS          60      /* 2 s; a new pine refreshes it, never stacks. */
#define BOOST_FACTOR         1.4f
#define SHOWER_FLAKES        12
#define SHOWER_LIFETIME_S    0.7f

/* Other skiers: own downhill speed (always below START_SCROLL) and a weave. */
#define NPC_SPEED_MIN        70
#define NPC_SPEED_MAX        110
#define NPC_WEAVE_PX         26.0f
#define NPC_WEAVE_RAD_S      3.14159265f   /* Half a weave per second each way. */
#define NPC_DODGE_SPEED      220.0f  /* Sidestep around gates and pines, px/s. */
#define NPC_DODGE_AHEAD      140.0f  /* Looks this far down the slope. */
#define NPC_POINTS           5U

/* Dogs run straight across; a hit trips the skier and scares the dog off. */
#define DOG_SPEED_MIN        70
#define DOG_SPEED_MAX        110
#define DOG_FLEE             2.0f    /* A startled dog runs this much faster. */
#define DOG_POINTS           10U
#define STUMBLE_TICKS        24      /* 0.8 s at 30 Hz. */
#define STUMBLE_SLOW         0.5f    /* Slope speed while stumbling. */
#define STUMBLE_WOBBLE_DEG   22.0f

/* Avalanche chase, in milliseconds and pixels. Gaps count from the end of the
 * previous chase (the moment it is outrun) to the start of the next front. */
#define AVAL_FIRST_MS        40000
#define AVAL_GAP_MS          35000
#define AVAL_GAP_STEP_MS     3000    /* Each later gap is this much shorter... */
#define AVAL_GAP_FLOOR_MS    20000   /* ...but never shorter than this. */
#define AVAL_WARN_MS         2000    /* Banner before the front starts. */
#define AVAL_SURVIVE_MS      20000
#define AVAL_CLOSE           10.0f   /* Front speed toward the skier, px/s... */
#define AVAL_CLOSE_STEP      3.0f    /* ...plus this for each avalanche after the first. */
#define AVAL_PUSH            30.0f   /* A boost pushes it back this fast, px/s. */
#define AVAL_START_Y         60.0f   /* Leading edge when it appears, just under the HUD. */
#define AVAL_MIN_Y           60.0f   /* Pushed back no further during a chase. */
#define AVAL_REACH           14.0f   /* Buried once the edge is this close above the feet. */
#define AVAL_RECEDE          160.0f  /* Rolling back off the top, px/s. */
#define AVAL_POINTS          25U
#define TUMBLE_MS            1000    /* Surf rescue: tumbling after the crash... */
#define WAVE_MS              1000    /* ...then riding the wave, JUMP to get off. */
#define RESCUE_PUSHBACK      80.0f   /* A rescue leaves the front this far behind. */
#define RESCUE_SLOW          0.5f    /* Slope speed while tumbling and surfing. */

/* Ramp jumps and the 360 spin. */
#define RAMP_JUMP_TICKS      36      /* 1.2 s at 30 Hz. */
#define RAMP_JUMP_HEIGHT     48.0f
#define SPIN_TICKS           18      /* 0.6 s for a full turn. */
#define SPIN_POINTS          25U

/* Presses that act on the next tick, whatever reported them. */
enum {
    PRESS_START = 1U << 0,       /* Tap on the title or game over card. */
    PRESS_PAUSE = 1U << 1,       /* HUD pause button. */
    PRESS_RESUME = 1U << 2,      /* Pause menu RESUME. */
    PRESS_QUIT = 1U << 3,        /* Pause menu QUIT TO MENU. */
    PRESS_JUMP = 1U << 4,        /* JUMP button or Space. */
    PRESS_TOGGLE = 1U << 5,      /* Engine pause key: pause or resume. */
};

/* One joystick slot as the model keeps it between samples. */
typedef struct {
    float x;                     /* Stick, while connected. */
    bool stick_live;             /* The stick left the dead zone since the slot connected. */
    bool a_pressed, start_pressed;   /* Waiting for the next tick. */
    uint32_t silent_ticks;       /* Samples since it was last connected. */
} pad_slot_t;

struct app_game {
    app_game_config_t config;
    app_game_world_t world;
    float dt;
    float skier_vx;
    float target_x;
    float skis_vx;
    struct {
        bool down;
        bool latched;            /* Started on a button or carried across screens: never steers. */
        int32_t id, x;
    } touch[APP_GAME_MAX_TOUCHES];
    uint8_t jump_ticks;
    uint8_t jump_total;          /* Length of the current jump, ticks. */
    float jump_peak;             /* Height of the current jump, px. */
    uint8_t spin_ticks;
    uint8_t stumble_ticks;
    uint32_t aval_ticks;         /* Until the next front starts (quiet and warning). */
    uint32_t survive_ticks;      /* Left to survive in the current chase. */
    uint32_t rescue_ticks;       /* Left in the current rescue stage. */
    bool rescue_used;            /* One surf rescue per avalanche. */
    uint8_t boost_ticks;
    uint32_t rng;
    int32_t spawn_timer_ms;
    int32_t spawn_min_ms, spawn_max_ms;
    uint32_t spawn_count;
    int32_t crash_ms;
    float tilt_x, tilt_y;        /* Latest sample, g. */
    float tilt_zero_x;
    uint8_t presses;             /* PRESS_* flags waiting for the next tick. */
    pad_slot_t pad[APP_GAME_MAX_PADS];
};

static uint32_t rng_next(app_game_handle_t g)
{
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int32_t rng_between(app_game_handle_t g, int32_t lo, int32_t hi)
{
    return lo + (int32_t)(rng_next(g) % (uint32_t)(hi - lo + 1));
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t ms_to_ticks(app_game_handle_t g, uint32_t ms)
{
    return ms * g->config.tick_hz / 1000U;
}

/* Fingers already down when the screen changes must not act on the new one. */
static void latch_all(app_game_handle_t g)
{
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        g->touch[i].latched = g->touch[i].down;
    }
}

static app_game_item_t *free_item(app_game_handle_t g)
{
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        if (!g->world.items[i].alive) {
            return &g->world.items[i];
        }
    }
    return NULL;
}

static void place_item(app_game_item_t *item, app_game_item_kind_t kind, float x, float y)
{
    memset(item, 0, sizeof(*item));
    item->alive = true;
    item->kind = kind;
    item->pos.x = x;
    item->pos.y = y;
}

/* A gate keeps its opening fair: nearby objects inside its span are removed. */
static void spawn_gate(app_game_handle_t g, float y)
{
    const float max_x = (float)g->config.width - GATE_EDGE_MARGIN - (float)APP_GAME_GATE_WIDTH;
    const float x = (float)rng_between(g, (int32_t)GATE_EDGE_MARGIN, (int32_t)max_x);
    app_game_item_t *gate = free_item(g);
    if (!gate) {
        return;
    }
    place_item(gate, APP_GAME_ITEM_GATE, x, y);
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        app_game_item_t *other = &g->world.items[i];
        if (other->alive && other->kind != APP_GAME_ITEM_GATE &&
                fabsf(other->pos.y - y) < GATE_CLEAR_Y &&
                other->pos.x > x - GATE_CLEAR_X &&
                other->pos.x < x + (float)APP_GAME_GATE_WIDTH + GATE_CLEAR_X) {
            other->alive = false;
        }
    }
}

/* Skiers and dogs keep off gates: none starts near one on screen or just
 * before the next one is due. */
static bool near_gate(app_game_handle_t g, float y)
{
    const uint32_t to_gate = GATE_EVERY - g->spawn_count % GATE_EVERY;
    if (to_gate <= GATE_KEEP_SLOTS) {
        return true;
    }
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &g->world.items[i];
        if (it->alive && it->kind == APP_GAME_ITEM_GATE && fabsf(it->pos.y - y) < GATE_KEEP_Y) {
            return true;
        }
    }
    return false;
}

static void spawn_skier(app_game_handle_t g, app_game_item_t *item, float x, float y)
{
    place_item(item, APP_GAME_ITEM_SKIER, clampf(x, 50.0f, (float)g->config.width - 50.0f), y);
    item->center_x = item->pos.x;
    item->downhill = (float)rng_between(g, NPC_SPEED_MIN, NPC_SPEED_MAX);
    item->phase = (float)rng_between(g, 0, 628) / 100.0f;
    item->variant = (uint8_t)rng_between(g, 0, 3);
}

static void spawn_dog(app_game_handle_t g, app_game_item_t *item, float x, float y)
{
    place_item(item, APP_GAME_ITEM_DOG, clampf(x, 40.0f, (float)g->config.width - 40.0f), y);
    const float speed = (float)rng_between(g, DOG_SPEED_MIN, DOG_SPEED_MAX);
    item->vx = rng_next(g) % 2U ? speed : -speed;
    item->variant = (uint8_t)(rng_next(g) % 2U);
}

static void spawn_next(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const float y = (float)g->config.height + SPAWN_MARGIN_Y;
    if (++g->spawn_count % GATE_EVERY == 0) {
        spawn_gate(g, y);
        w->scroll_speed = fminf(MAX_SCROLL, w->scroll_speed + SCROLL_STEP);
        if (g->spawn_min_ms > SPAWN_FLOOR_MS) {
            g->spawn_min_ms -= SPAWN_STEP_MS;
            g->spawn_max_ms -= SPAWN_STEP_MS;
        }
        g->spawn_timer_ms = GATE_PAUSE_MS;
        return;
    }
    const uint32_t roll = rng_next(g) % SPAWN_ROLL;
    const float x = (float)rng_between(g, -10, (int32_t)g->config.width + 10);
    app_game_item_t *item = free_item(g);
    if (item && roll < TREE_ROLLS) {
        place_item(item, APP_GAME_ITEM_TREE, x, y);
    } else if (item && roll < TREE_ROLLS + RAMP_ROLLS) {
        /* Ramps stay fully on screen so their lip can be reached. */
        place_item(item, APP_GAME_ITEM_RAMP, clampf(x, 40.0f, (float)g->config.width - 40.0f), y);
    } else if (item && roll < TREE_ROLLS + RAMP_ROLLS + SKIER_ROLLS + DOG_ROLLS && !near_gate(g, y)) {
        if (roll < TREE_ROLLS + RAMP_ROLLS + SKIER_ROLLS) {
            spawn_skier(g, item, x, y);
        } else {
            spawn_dog(g, item, x, y);
        }
    }
    g->spawn_timer_ms = rng_between(g, g->spawn_min_ms, g->spawn_max_ms);
}

static void start_run(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    memset(w->items, 0, sizeof(w->items));
    w->phase = APP_GAME_PHASE_PLAY;
    w->score = 0;
    w->gates = 0;
    w->lean = 0;
    w->trail_count = 0;
    w->popup_life = 0.0f;
    w->headline_life = 0.0f;
    w->scroll_speed = START_SCROLL;
    w->skier.x = (float)g->config.width * 0.5f;
    w->skier.y = SKIER_Y;
    g->target_x = w->skier.x;
    g->skier_vx = 0.0f;
    g->spawn_min_ms = SPAWN_MIN_MS;
    g->spawn_max_ms = SPAWN_MAX_MS;
    g->spawn_count = 0;
    g->spawn_timer_ms = SPAWN_MAX_MS;
    g->tilt_zero_x = g->tilt_x;   /* Calibrate: however it is held now is level. */
    g->jump_ticks = 0;
    g->jump_total = 0;
    g->spin_ticks = 0;
    g->stumble_ticks = 0;
    g->boost_ticks = 0;
    w->airborne = false;
    w->boosting = false;
    w->ramp_air = false;
    w->spinning = false;
    w->spin_angle = 0.0f;
    w->spins = 0;
    w->jumps = 0;
    w->stumbling = false;
    w->wobble = 0.0f;
    w->avalanche = APP_GAME_AVALANCHE_NONE;
    w->avalanche_y = 0.0f;
    w->avalanche_left = 0.0f;
    w->avalanches = 0;
    w->rescue = APP_GAME_RESCUE_NONE;
    w->buried = false;
    g->aval_ticks = ms_to_ticks(g, AVAL_FIRST_MS);
    g->survive_ticks = 0;
    g->rescue_ticks = 0;
    g->rescue_used = false;
    w->jump_height = 0.0f;
    memset(w->shower, 0, sizeof(w->shower));
}

static float tilt_axis(float offset_g)
{
    const float magnitude = fabsf(offset_g);
    if (magnitude < TILT_DEADZONE_G) {
        return 0.0f;
    }
    const float scaled = clampf((magnitude - TILT_DEADZONE_G) / (TILT_FULL_G - TILT_DEADZONE_G), 0.0f, 1.0f);
    return offset_g < 0.0f ? -scaled : scaled;
}

/* The slot whose stick steers now, or -1: it holds the steering role, is
 * connected and its stick has moved, so a joystick used only for buttons
 * leaves steering to tilt. */
static int steering_stick(app_game_handle_t g)
{
    const app_game_world_t *w = &g->world;
    for (int i = 0; w->pad_enabled && i < APP_GAME_MAX_PADS; ++i) {
        if ((w->role[i] & APP_GAME_ROLE_STEER) && w->slot[i] == APP_GAME_SLOT_CONNECTED && g->pad[i].stick_live) {
            return i;
        }
    }
    return -1;
}

static void steer_skier(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    int steer = -1;
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        if (g->touch[i].down && !g->touch[i].latched) {
            steer = i;
            break;
        }
    }
    const bool touching = steer >= 0;
    const int stick = steering_stick(g);
    if (touching) {
        g->target_x = (float)g->touch[steer].x;
    }
    if (!touching && stick >= 0) {
        /* Joystick: the stick sets a target speed, like tilt. */
        const float raw = g->pad[stick].x;
        const float x = fabsf(raw) < PAD_DEADZONE ? 0.0f : clampf(raw, -1.0f, 1.0f);
        g->skier_vx += (SKIER_MAX_SPEED * x - g->skier_vx) * TILT_RESPONSE * g->dt;
        g->target_x = w->skier.x;
    } else if (!touching && w->tilt_enabled) {
        /* Tilt sets a target speed; the skier eases toward it. */
        const float wanted = SKIER_MAX_SPEED * tilt_axis(TILT_SIGN_X * (g->tilt_x - g->tilt_zero_x));
        g->skier_vx += (wanted - g->skier_vx) * TILT_RESPONSE * g->dt;
        g->target_x = w->skier.x;
    } else {
        g->skier_vx = clampf(STEER_GAIN * (g->target_x - w->skier.x), -SKIER_MAX_SPEED, SKIER_MAX_SPEED);
    }
    w->skier.x = clampf(w->skier.x + g->skier_vx * g->dt, SKIER_MIN_X, (float)g->config.width - SKIER_MIN_X);
    w->lean = g->skier_vx < -LEAN_SPEED ? -1 : (g->skier_vx > LEAN_SPEED ? 1 : 0);
}

static void push_trail(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (w->trail_count == APP_GAME_TRAIL) {
        memmove(&w->trail[0], &w->trail[1], sizeof(w->trail[0]) * (APP_GAME_TRAIL - 1));
        --w->trail_count;
    }
    w->trail[w->trail_count++] = w->skier;
}

static void scroll_trail(app_game_handle_t g, float dy)
{
    for (int i = 0; i < g->world.trail_count; ++i) {
        g->world.trail[i].y -= dy;
    }
}

static bool hits_tree(const app_game_world_t *w, const app_game_item_t *tree)
{
    return fabsf(tree->pos.x - w->skier.x) < TREE_HALF_W + SKIER_HALF_W &&
           fabsf(tree->pos.y - w->skier.y) < TREE_HALF_H + SKIER_HALF_H;
}

static void end_run(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    w->phase = APP_GAME_PHASE_CRASH;
    w->skis = w->skier;
    w->skis_angle = 0.0f;
    g->skis_vx = g->skier_vx * 1.5f;
    g->crash_ms = CRASH_MS;
    if (w->score > w->best) {
        w->best = w->score;
    }
}

/* Big messages get their own slot so a score popup never hides them. */
static void show_headline(app_game_handle_t g, const char *text)
{
    snprintf(g->world.headline, sizeof(g->world.headline), "%s", text);
    g->world.headline_life = 1.0f;
}

static void show_popup(app_game_handle_t g, float x, float y, uint8_t points, const char *text)
{
    app_game_world_t *w = &g->world;
    w->popup.x = x;
    w->popup.y = y;
    w->popup_life = 1.0f;
    w->popup_points = points;
    snprintf(w->popup_text, sizeof(w->popup_text), "%s", text);
}

/* The skier stops dead: no jump, spin or stumble carries on. */
static void stop_moves(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    g->jump_ticks = 0;
    g->spin_ticks = 0;
    g->stumble_ticks = 0;
    w->airborne = false;
    w->ramp_air = false;
    w->spinning = false;
    w->spin_angle = 0.0f;
    w->stumbling = false;
    w->wobble = 0.0f;
    w->jump_height = 0.0f;
}

/* A crash ends the run, except the first one in a chase, which starts the
 * surf rescue. Collisions during a rescue are ignored. */
static void crash(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (w->rescue != APP_GAME_RESCUE_NONE) {
        return;
    }
    if (w->avalanche == APP_GAME_AVALANCHE_CHASE && !g->rescue_used) {
        stop_moves(g);
        g->rescue_used = true;
        g->rescue_ticks = ms_to_ticks(g, TUMBLE_MS);
        g->skier_vx = 0.0f;
        w->rescue = APP_GAME_RESCUE_TUMBLE;
        return;
    }
    end_run(g);
}

static void bury(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    stop_moves(g);
    w->rescue = APP_GAME_RESCUE_NONE;
    w->buried = true;
    end_run(g);
    g->skis_vx = 0.0f;
    show_headline(g, "BURIED!");
}

static uint32_t gap_ticks(app_game_handle_t g)
{
    /* After avalanche n (1-based): 35 s, 32 s, 29 s, ... never under 20 s. */
    const int32_t gap = AVAL_GAP_MS - AVAL_GAP_STEP_MS * (int32_t)(g->world.avalanches - 1U);
    return ms_to_ticks(g, (uint32_t)(gap > AVAL_GAP_FLOOR_MS ? gap : AVAL_GAP_FLOOR_MS));
}

/* Countdown, banner and the chase itself. Runs before collisions so that
 * burial wins over a crash in the same tick. */
static void update_avalanche(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const float reach = w->skier.y - AVAL_REACH;
    if (w->avalanche == APP_GAME_AVALANCHE_RECEDING) {
        w->avalanche_y -= AVAL_RECEDE * g->dt;
    }
    if (w->avalanche != APP_GAME_AVALANCHE_CHASE) {
        if (g->aval_ticks > 0) {
            --g->aval_ticks;
        }
        if (w->avalanche == APP_GAME_AVALANCHE_RECEDING && w->avalanche_y > -40.0f) {
            return;                       /* Still rolling away. */
        }
        if (g->aval_ticks == 0) {
            w->avalanche = APP_GAME_AVALANCHE_CHASE;
            w->avalanche_y = AVAL_START_Y;
            w->avalanche_left = 1.0f;
            ++w->avalanches;
            g->survive_ticks = ms_to_ticks(g, AVAL_SURVIVE_MS);
            g->rescue_used = false;
        } else {
            w->avalanche = g->aval_ticks <= ms_to_ticks(g, AVAL_WARN_MS) ?
                           APP_GAME_AVALANCHE_WARNING : APP_GAME_AVALANCHE_NONE;
            w->avalanche_y = w->avalanche == APP_GAME_AVALANCHE_NONE ? 0.0f : w->avalanche_y;
        }
        return;
    }
    if (w->rescue == APP_GAME_RESCUE_TUMBLE) {
        /* The front catches up with the tumbling skier. */
        w->avalanche_y += (reach + 8.0f - w->avalanche_y) * clampf(6.0f * g->dt, 0.0f, 1.0f);
        if (--g->rescue_ticks == 0) {
            w->rescue = APP_GAME_RESCUE_WAVE;
            g->rescue_ticks = ms_to_ticks(g, WAVE_MS);
        }
        return;
    }
    if (w->rescue == APP_GAME_RESCUE_WAVE) {
        w->avalanche_y = reach + 8.0f;    /* Riding the crest. */
        if (--g->rescue_ticks == 0) {
            bury(g);
        }
        return;
    }
    const float close = AVAL_CLOSE + AVAL_CLOSE_STEP * (float)(w->avalanches - 1U);
    w->avalanche_y += (w->boosting ? -AVAL_PUSH : close) * g->dt;
    w->avalanche_y = fmaxf(w->avalanche_y, AVAL_MIN_Y);
    if (w->avalanche_y >= reach) {
        bury(g);
        return;
    }
    if (g->survive_ticks > 0) {
        --g->survive_ticks;
    }
    w->avalanche_left = (float)g->survive_ticks / (float)ms_to_ticks(g, AVAL_SURVIVE_MS);
}

/* After collisions: a crash this tick already started a rescue or ended the
 * run, so it wins over outrunning the front. */
static void check_outran(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (w->phase != APP_GAME_PHASE_PLAY || w->avalanche != APP_GAME_AVALANCHE_CHASE ||
            w->rescue != APP_GAME_RESCUE_NONE || g->survive_ticks > 0) {
        return;
    }
    w->score += AVAL_POINTS;
    w->avalanche = APP_GAME_AVALANCHE_RECEDING;
    w->avalanche_left = 0.0f;
    g->aval_ticks = gap_ticks(g);
    show_headline(g, "OUTRAN IT!");
}

/* A gate scores when its flags cross the skier's line with the skier between them. */
static void check_gate(app_game_handle_t g, app_game_item_t *gate, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (gate->passed || previous_y < w->skier.y || gate->pos.y >= w->skier.y) {
        return;
    }
    gate->passed = true;
    const float left = gate->pos.x + GATE_INSET;
    const float right = gate->pos.x + (float)APP_GAME_GATE_WIDTH - GATE_INSET;
    if (w->skier.x > left && w->skier.x < right) {
        w->score += GATE_POINTS;
        ++w->gates;
        show_popup(g, gate->pos.x + (float)APP_GAME_GATE_WIDTH * 0.5f, w->skier.y - 24.0f,
                   (uint8_t)GATE_POINTS, "+10");
    }
}

static void emit_shower(app_game_handle_t g, float x, float y)
{
    int left = SHOWER_FLAKES;
    for (int i = 0; i < APP_GAME_MAX_SHOWER && left > 0; ++i) {
        app_game_flake_t *f = &g->world.shower[i];
        if (f->life <= 0.0f) {
            f->pos.x = x + (float)rng_between(g, -12, 12);
            f->pos.y = y - (float)rng_between(g, 10, 34);
            f->vy = (float)rng_between(g, 20, 70);
            f->life = 1.0f;
            --left;
        }
    }
}

/* Something passing under the airborne skier, counted once. */
static bool jumped_over(const app_game_world_t *w, app_game_item_t *item, float previous_y, float clear_x)
{
    if (item->passed || previous_y < w->skier.y || item->pos.y >= w->skier.y ||
            fabsf(item->pos.x - w->skier.x) > clear_x) {
        return false;
    }
    item->passed = true;
    return true;
}

/* A pine that passes under the airborne skier counts once: points, a snow
 * shower from its branches and a short speed boost (refreshed, not stacked). */
static void clear_pine(app_game_handle_t g, app_game_item_t *tree, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (!jumped_over(w, tree, previous_y, PINE_CLEAR_X)) {
        return;
    }
    w->score += PINE_POINTS;
    g->boost_ticks = BOOST_TICKS;
    w->boosting = true;
    show_popup(g, tree->pos.x, w->skier.y - 30.0f, (uint8_t)PINE_POINTS, "+5");
    emit_shower(g, tree->pos.x, tree->pos.y);
}

static void launch(app_game_handle_t g, uint8_t ticks, float peak)
{
    g->jump_ticks = ticks;
    g->jump_total = ticks;
    g->jump_peak = peak;
    g->world.airborne = true;
}

/* A spin that finishes on the landing tick still counts; one still turning
 * when the skis touch down is a crash. */
static void update_jump(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    if (g->spin_ticks > 0) {
        --g->spin_ticks;
        w->spin_angle = 360.0f * (1.0f - (float)g->spin_ticks / (float)SPIN_TICKS);
        if (g->spin_ticks == 0) {
            w->spinning = false;
            w->spin_angle = 0.0f;
            w->score += SPIN_POINTS;
            ++w->spins;
            show_headline(g, "360!");
        }
    }
    if (g->jump_ticks > 0) {
        --g->jump_ticks;
        const float t = 1.0f - (float)g->jump_ticks / (float)g->jump_total;
        w->jump_height = g->jump_peak * sinf(3.14159265f * t);
        w->airborne = g->jump_ticks > 0;
        if (!w->airborne) {
            w->jump_height = 0.0f;
            w->ramp_air = false;
            if (w->spinning) {
                g->spin_ticks = 0;
                w->spinning = false;
                crash(g);
            }
        }
    }
    if (g->boost_ticks > 0 && --g->boost_ticks == 0) {
        w->boosting = false;
    }
    if (g->stumble_ticks > 0) {
        --g->stumble_ticks;
        const float left = (float)g->stumble_ticks / (float)STUMBLE_TICKS;
        w->wobble = STUMBLE_WOBBLE_DEG * left * sinf((float)g->stumble_ticks * 0.9f);
        w->stumbling = g->stumble_ticks > 0;
    }
    for (int i = 0; i < APP_GAME_MAX_SHOWER; ++i) {
        app_game_flake_t *f = &w->shower[i];
        if (f->life > 0.0f) {
            f->pos.y += f->vy * g->dt;
            f->life -= g->dt / SHOWER_LIFETIME_S;
        }
    }
}

static bool overlaps(const app_game_world_t *w, const app_game_item_t *it, float half_w, float half_h)
{
    return fabsf(it->pos.x - w->skier.x) < half_w + SKIER_HALF_W &&
           fabsf(it->pos.y - w->skier.y) < half_h + SKIER_HALF_H;
}

/* Another skier weaves around its own line and shifts that line aside when a
 * gate or a pine is coming up on it. */
static void move_skier(app_game_handle_t g, app_game_item_t *npc)
{
    const app_game_world_t *w = &g->world;
    npc->pos.y += npc->downhill * g->dt;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        const app_game_item_t *it = &w->items[i];
        const float ahead = it->pos.y - npc->pos.y;
        if (!it->alive || ahead < -30.0f || ahead > NPC_DODGE_AHEAD) {
            continue;
        }
        float lo, hi;
        if (it->kind == APP_GAME_ITEM_GATE) {
            lo = it->pos.x - NPC_WEAVE_PX - 16.0f;
            hi = it->pos.x + (float)APP_GAME_GATE_WIDTH + NPC_WEAVE_PX + 16.0f;
        } else if (it->kind == APP_GAME_ITEM_TREE && ahead > 0.0f && ahead < 60.0f) {
            lo = it->pos.x - 22.0f - NPC_WEAVE_PX;
            hi = it->pos.x + 22.0f + NPC_WEAVE_PX;
        } else {
            continue;
        }
        if (npc->center_x > lo && npc->center_x < hi) {
            const float step = NPC_DODGE_SPEED * g->dt;
            const bool go_left = npc->center_x - lo < hi - npc->center_x ? lo > 40.0f : hi > (float)g->config.width - 40.0f;
            npc->center_x += go_left ? -step : step;
        }
    }
    npc->center_x = clampf(npc->center_x, 40.0f, (float)g->config.width - 40.0f);
    npc->phase += NPC_WEAVE_RAD_S * g->dt;
    const float swing = cosf(npc->phase);
    npc->pos.x = npc->center_x + NPC_WEAVE_PX * sinf(npc->phase);
    npc->lean = swing > 0.35f ? 1 : (swing < -0.35f ? -1 : 0);
}

static void hit_skier(app_game_handle_t g, app_game_item_t *npc, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (w->airborne) {
        if (jumped_over(w, npc, previous_y, CLEAR_X)) {
            w->score += NPC_POINTS;
            show_popup(g, npc->pos.x, w->skier.y - 30.0f, (uint8_t)NPC_POINTS, "+5");
        }
    } else if (!npc->passed && overlaps(w, npc, NPC_HALF_W, NPC_HALF_H)) {
        crash(g);
    }
}

static void hit_dog(app_game_handle_t g, app_game_item_t *dog, float previous_y)
{
    app_game_world_t *w = &g->world;
    if (w->airborne) {
        if (jumped_over(w, dog, previous_y, CLEAR_X)) {
            w->score += DOG_POINTS;
            show_popup(g, dog->pos.x, w->skier.y - 30.0f, (uint8_t)DOG_POINTS, "+10");
        }
    } else if (!dog->passed && overlaps(w, dog, DOG_HALF_W, DOG_HALF_H)) {
        dog->passed = true;
        dog->vx *= DOG_FLEE;
        g->stumble_ticks = STUMBLE_TICKS;
        w->stumbling = true;
    }
}

static void update_items(app_game_handle_t g, float dy)
{
    app_game_world_t *w = &g->world;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        app_game_item_t *item = &w->items[i];
        if (!item->alive) {
            continue;
        }
        const float previous_y = item->pos.y;
        item->pos.y -= dy;
        if (item->kind == APP_GAME_ITEM_SKIER) {
            move_skier(g, item);
        } else if (item->kind == APP_GAME_ITEM_DOG) {
            item->pos.x += item->vx * g->dt;
        }
        if (item->pos.y < DESPAWN_Y || item->pos.y > (float)g->config.height + 2.0f * SPAWN_MARGIN_Y ||
                item->pos.x < -40.0f || item->pos.x > (float)g->config.width + 40.0f) {
            item->alive = false;
            continue;
        }
        if (w->phase != APP_GAME_PHASE_PLAY || w->rescue != APP_GAME_RESCUE_NONE) {
            continue;
        }
        if (item->kind == APP_GAME_ITEM_GATE) {
            check_gate(g, item, previous_y);
        } else if (item->kind == APP_GAME_ITEM_RAMP) {
            /* The lip crossing the skier's line on the ground launches once. */
            if (!w->airborne && !item->passed && previous_y >= w->skier.y && item->pos.y < w->skier.y &&
                    fabsf(item->pos.x - w->skier.x) < RAMP_HALF_W) {
                item->passed = true;
                launch(g, RAMP_JUMP_TICKS, RAMP_JUMP_HEIGHT);
                w->ramp_air = true;
            }
        } else if (item->kind == APP_GAME_ITEM_SKIER) {
            hit_skier(g, item, previous_y);
        } else if (item->kind == APP_GAME_ITEM_DOG) {
            hit_dog(g, item, previous_y);
        } else if (item->kind == APP_GAME_ITEM_TREE) {
            if (w->airborne) {
                clear_pine(g, item, previous_y);   /* Sailing over: no collision. */
            } else if (hits_tree(w, item)) {
                crash(g);                          /* Includes landing on a pine. */
            }
        }
    }
}

static void update_crash(app_game_handle_t g, int32_t step_ms, float dy)
{
    app_game_world_t *w = &g->world;
    w->skier.y -= dy;                     /* The fallen skier stays on the slope. */
    if (w->buried) {
        /* The snow rolls on over the skier. */
        w->avalanche_y = fminf(w->avalanche_y + 90.0f * g->dt, w->skier.y + 40.0f);
    }
    w->skis.x += g->skis_vx * g->dt;
    w->skis.y -= dy * 0.5f;
    w->skis_angle += SKIS_SPIN_DEG_S * g->dt;
    g->crash_ms -= step_ms;
    if (g->crash_ms <= 0) {
        w->phase = APP_GAME_PHASE_OVER;
        latch_all(g);
    }
}

app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *ret_handle)
{
    if (!ret_handle) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    *ret_handle = NULL;
    if (!config || !config->width || !config->height || !config->tick_hz || config->tick_hz > 240) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    app_game_handle_t game = calloc(1, sizeof(*game));
    if (!game) {
        return APP_GAME_NO_MEMORY;
    }
    game->config = *config;
    game->dt = 1.0f / (float)config->tick_hz;
    game->world.tilt_enabled = true;
    game->world.channel = APP_GAME_DEFAULT_CHANNEL;
    app_game_reset(game);
    *ret_handle = game;
    return APP_GAME_OK;
}

void app_game_destroy(app_game_handle_t *handle)
{
    if (handle) {
        free(*handle);
        *handle = NULL;
    }
}

/* A slot still counts for its role while connected or silent for at most
 * APP_GAME_ROLE_FALLBACK_MS, so a short dropout doesn't hand the role over. */
static bool slot_present(app_game_handle_t g, int i)
{
    const app_game_slot_status_t status = g->world.slot[i];
    return status == APP_GAME_SLOT_CONNECTED ||
           (status == APP_GAME_SLOT_RESERVED && g->pad[i].silent_ticks <= ms_to_ticks(g, APP_GAME_ROLE_FALLBACK_MS));
}

/* Tandem: P1 steers, P2 jumps. Whoever is present covers a missing partner. */
static void assign_roles(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    memset(w->role, 0, sizeof(w->role));
    if (!w->pad_enabled) {
        return;
    }
    const bool p1 = slot_present(g, 0), p2 = slot_present(g, 1);
    if (p1 || p2) {
        w->role[p1 ? 0 : 1] |= APP_GAME_ROLE_STEER;
        w->role[p2 ? 1 : 0] |= APP_GAME_ROLE_JUMP;
    }
}

void app_game_reset(app_game_handle_t game)
{
    if (!game) {
        return;
    }
    app_game_world_t *w = &game->world;
    const uint32_t best = w->best;
    const bool tilt = w->tilt_enabled, pad = w->pad_enabled;
    const uint8_t channel = w->channel;
    const app_game_radio_t radio = w->radio;
    app_game_slot_status_t slot[APP_GAME_MAX_PADS];
    memcpy(slot, w->slot, sizeof(slot));
    memset(w, 0, sizeof(*w));
    w->tilt_enabled = tilt;
    w->pad_enabled = pad;
    w->channel = channel;
    w->radio = radio;
    memcpy(w->slot, slot, sizeof(slot));
    w->phase = APP_GAME_PHASE_MENU;
    w->best = best;
    w->scroll_speed = START_SCROLL;
    w->skier.x = (float)game->config.width * 0.5f;
    w->skier.y = SKIER_Y;
    game->rng = game->config.seed ? game->config.seed : 0x2545F491U;
    game->presses = 0;
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        game->pad[i].a_pressed = game->pad[i].start_pressed = false;
    }
    assign_roles(game);
    latch_all(game);
}

void app_game_set_paused(app_game_handle_t game, bool paused)
{
    if (game) {
        game->world.paused = paused;
    }
}

static bool inside(int32_t x, int32_t y, int32_t bx, int32_t by, int32_t bw, int32_t bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* Pause menu: Resume re-levels tilt to the current grip, Tilt toggles steering,
 * PAD and CH share a row, Quit returns to the title. Every press here is
 * latched so it never steers. */
static void handle_pause_menu(app_game_handle_t game, int32_t x, int32_t y)
{
    const int32_t bx = APP_GAME_MENU_BUTTON_X, bw = APP_GAME_MENU_BUTTON_W, bh = APP_GAME_MENU_BUTTON_H;
    if (inside(x, y, bx, APP_GAME_MENU_RESUME_Y, bw, bh)) {
        game->presses |= PRESS_RESUME;
    } else if (inside(x, y, bx, APP_GAME_MENU_TILT_Y, bw, bh)) {
        game->world.tilt_enabled = !game->world.tilt_enabled;
    } else if (inside(x, y, bx, APP_GAME_MENU_PAD_Y, APP_GAME_MENU_PAD_W, bh)) {
        app_game_set_pad_enabled(game, !game->world.pad_enabled);
    } else if (inside(x, y, APP_GAME_MENU_CH_X, APP_GAME_MENU_PAD_Y, APP_GAME_MENU_CH_W, bh)) {
        app_game_next_channel(game);
    } else if (inside(x, y, bx, APP_GAME_MENU_QUIT_Y, bw, bh)) {
        game->presses |= PRESS_QUIT;
    }
}

static bool on_jump_button(int32_t x, int32_t y)
{
    const int32_t dx = x - APP_GAME_JUMP_BUTTON_X, dy = y - APP_GAME_JUMP_BUTTON_Y;
    return dx * dx + dy * dy <= APP_GAME_JUMP_BUTTON_R * APP_GAME_JUMP_BUTTON_R;
}

/* A new press: returns true when it hit a button (the finger must not steer). */
static bool handle_press(app_game_handle_t game, int32_t x, int32_t y)
{
    app_game_world_t *w = &game->world;
    if (w->paused) {
        handle_pause_menu(game, x, y);
        return true;
    }
    if (w->phase == APP_GAME_PHASE_MENU || w->phase == APP_GAME_PHASE_OVER) {
        if (inside(x, y, APP_GAME_TILT_BUTTON_X, APP_GAME_TILT_BUTTON_Y,
                   APP_GAME_TILT_BUTTON_W, APP_GAME_TILT_BUTTON_H)) {
            w->tilt_enabled = !w->tilt_enabled;
        } else if (inside(x, y, APP_GAME_PAD_BUTTON_X, APP_GAME_TILT_BUTTON_Y,
                          APP_GAME_TILT_BUTTON_W, APP_GAME_TILT_BUTTON_H)) {
            app_game_set_pad_enabled(game, !w->pad_enabled);
        } else if (inside(x, y, APP_GAME_CH_BUTTON_X, APP_GAME_TILT_BUTTON_Y,
                          APP_GAME_CH_BUTTON_W, APP_GAME_TILT_BUTTON_H)) {
            app_game_next_channel(game);
        } else {
            game->presses |= PRESS_START;
            return false;                /* The starting finger may steer right away. */
        }
        return true;
    }
    if (inside(x, y, APP_GAME_PAUSE_BUTTON_X, APP_GAME_PAUSE_BUTTON_Y,
               APP_GAME_PAUSE_BUTTON_W, APP_GAME_PAUSE_BUTTON_H)) {
        game->presses |= PRESS_PAUSE;
        return true;
    }
    if (w->phase == APP_GAME_PHASE_PLAY && on_jump_button(x, y)) {
        game->presses |= PRESS_JUMP;
        return true;
    }
    return false;
}

void app_game_set_touch(app_game_handle_t game, int32_t track, int32_t x, int32_t y, bool pressed)
{
    if (!game) {
        return;
    }
    const int32_t max_x = game->config.width - 1, max_y = game->config.height - 1;
    x = x < 0 ? 0 : (x > max_x ? max_x : x);
    y = y < 0 ? 0 : (y > max_y ? max_y : y);
    int slot = -1;
    for (int i = 0; i < APP_GAME_MAX_TOUCHES; ++i) {
        if (game->touch[i].down && game->touch[i].id == track) {
            slot = i;
        }
    }
    for (int i = 0; slot < 0 && pressed && i < APP_GAME_MAX_TOUCHES; ++i) {
        if (!game->touch[i].down) {
            slot = i;                    /* A new finger takes a free slot. */
            game->touch[i].latched = false;
        }
    }
    if (slot < 0) {
        return;                          /* Release of an unknown finger, or a third one. */
    }
    const bool new_press = pressed && !game->touch[slot].down;
    game->touch[slot].id = track;
    game->touch[slot].x = x;
    game->touch[slot].down = pressed;
    if (!pressed) {
        game->touch[slot].latched = false;
        return;
    }
    if (new_press && handle_press(game, x, y)) {
        game->touch[slot].latched = true;
    }
}

void app_game_set_pointer(app_game_handle_t game, int32_t x, int32_t y, bool pressed)
{
    app_game_set_touch(game, 0, x, y, pressed);
}

void app_game_jump(app_game_handle_t game)
{
    if (game) {
        game->presses |= PRESS_JUMP;
    }
}

/* The one JUMP action of a tick: what it does depends on the skier's state. */
static void jump_now(app_game_handle_t game)
{
    app_game_world_t *w = &game->world;
    if (w->rescue == APP_GAME_RESCUE_WAVE) {
        /* Off the wave: the front falls back a little and the chase goes on. */
        w->rescue = APP_GAME_RESCUE_NONE;
        w->avalanche_y = fmaxf(AVAL_MIN_Y, w->skier.y - AVAL_REACH - RESCUE_PUSHBACK);
        launch(game, JUMP_TICKS, JUMP_HEIGHT);
    } else if (w->rescue != APP_GAME_RESCUE_NONE) {
        return;                          /* Still tumbling. */
    } else if (game->jump_ticks == 0) {
        launch(game, JUMP_TICKS, JUMP_HEIGHT);
    } else if (w->ramp_air && game->spin_ticks == 0) {
        game->spin_ticks = SPIN_TICKS;
        w->spinning = true;
        w->spin_angle = 0.0f;
    } else {
        return;                          /* Already in the air: nothing to do. */
    }
    ++w->jumps;
}

void app_game_set_tilt(app_game_handle_t game, float x_g, float y_g)
{
    if (game) {
        game->tilt_x = x_g;
        game->tilt_y = y_g;
    }
}

void app_game_set_tilt_enabled(app_game_handle_t game, bool enabled)
{
    if (game) {
        game->world.tilt_enabled = enabled;
    }
}

void app_game_set_pad_enabled(app_game_handle_t game, bool enabled)
{
    if (!game) {
        return;
    }
    game->world.pad_enabled = enabled;
    if (!enabled) {
        game->world.radio = APP_GAME_RADIO_OFF;
        memset(game->world.slot, 0, sizeof(game->world.slot));
        memset(game->world.joined, 0, sizeof(game->world.joined));
        memset(game->pad, 0, sizeof(game->pad));
    }
    assign_roles(game);
}

void app_game_next_channel(app_game_handle_t game)
{
    if (!game) {
        return;
    }
    const uint8_t ch = game->world.channel;
    game->world.channel = ch == 1U ? 6U : (ch == 6U ? 11U : 1U);
}

void app_game_set_inputs(app_game_handle_t game, const app_game_inputs_t *inputs)
{
    if (!game || !inputs || !game->world.pad_enabled) {
        return;
    }
    app_game_world_t *w = &game->world;
    w->radio = inputs->radio;
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        const app_game_pad_t *in = &inputs->pad[i];
        pad_slot_t *pad = &game->pad[i];
        if (w->slot[i] == APP_GAME_SLOT_EMPTY && in->status == APP_GAME_SLOT_CONNECTED) {
            w->joined[i] = (uint16_t)ms_to_ticks(game, JOIN_CONFIRM_MS);
        } else if (w->joined[i] > 0U && in->status != APP_GAME_SLOT_EMPTY) {
            --w->joined[i];
        } else {
            w->joined[i] = 0;
        }
        w->slot[i] = in->status;
        if (in->status != APP_GAME_SLOT_CONNECTED) {
            pad->x = 0.0f;
            pad->stick_live = false;     /* A returning joystick claims steering again by moving. */
            pad->silent_ticks += pad->silent_ticks < UINT32_MAX ? 1U : 0U;
            continue;
        }
        pad->x = in->x;
        pad->stick_live = pad->stick_live || fabsf(in->x) >= PAD_DEADZONE;
        pad->silent_ticks = 0;
        /* The receiver reports each press once, also across a reconnect, so
         * presses need no edge tracking here; they wait for the next tick. */
        pad->a_pressed = pad->a_pressed || in->a_pressed;
        pad->start_pressed = pad->start_pressed || in->start_pressed;
    }
    assign_roles(game);
}

static void resume(app_game_handle_t g)
{
    g->tilt_zero_x = g->tilt_x;          /* Re-level to however the board is held now. */
    g->world.paused = false;
}

static void quit_to_title(app_game_handle_t g)
{
    if (g->world.score > g->world.best) {
        g->world.best = g->world.score;
    }
    app_game_reset(g);
}

/* Act on every press since the previous tick at once, against the phase at
 * the start of this tick, so the order the presses arrived in never matters:
 * - paused: QUIT, else any resume (RESUME, START, the pause key or any A);
 * - title or game over: any A or a tap starts a run;
 * - in a run: START or the pause button pauses, else one JUMP action.
 * A press that starts, pauses or resumes is used up and never also jumps. */
static void resolve_presses(app_game_handle_t g)
{
    app_game_world_t *w = &g->world;
    const uint8_t touch = g->presses;
    bool any_a = false, any_start = false, jump_a = false;
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        pad_slot_t *pad = &g->pad[i];
        any_a = any_a || pad->a_pressed;
        any_start = any_start || pad->start_pressed;
        jump_a = jump_a || (pad->a_pressed && (w->role[i] & APP_GAME_ROLE_JUMP));
        pad->a_pressed = pad->start_pressed = false;
    }
    g->presses = 0;
    const bool toggle = any_start || (touch & PRESS_TOGGLE);
    if (w->paused) {
        if (touch & PRESS_QUIT) {
            quit_to_title(g);
        } else if (toggle || any_a || (touch & PRESS_RESUME)) {
            resume(g);
        }
    } else if (w->phase == APP_GAME_PHASE_MENU || w->phase == APP_GAME_PHASE_OVER) {
        if (any_a || (touch & PRESS_START)) {
            start_run(g);
        }
    } else if (toggle || (touch & PRESS_PAUSE)) {
        w->paused = true;                /* PLAY or CRASH. */
    } else if (w->phase == APP_GAME_PHASE_PLAY && (jump_a || (touch & PRESS_JUMP))) {
        jump_now(g);
    }
}

void app_game_toggle_pause(app_game_handle_t game)
{
    if (game) {
        game->presses |= PRESS_TOGGLE;
    }
}

void app_game_update(app_game_handle_t game)
{
    if (!game) {
        return;
    }
    resolve_presses(game);
    if (game->world.paused) {
        return;
    }
    app_game_world_t *w = &game->world;
    const int32_t step_ms = (int32_t)(1000U / game->config.tick_hz);
    ++w->tick;
    if (w->phase != APP_GAME_PHASE_PLAY && w->phase != APP_GAME_PHASE_CRASH) {
        return;
    }
    float dy = w->scroll_speed * game->dt * (game->boost_ticks > 0 ? BOOST_FACTOR : 1.0f) *
               (game->stumble_ticks > 0 ? STUMBLE_SLOW : 1.0f) *
               (w->rescue != APP_GAME_RESCUE_NONE ? RESCUE_SLOW : 1.0f);
    if (w->phase == APP_GAME_PHASE_CRASH) {
        /* Brake to a stop so the wipeout stays on screen. */
        const float left = (float)(game->crash_ms - (CRASH_MS - CRASH_BRAKE_MS)) / (float)CRASH_BRAKE_MS;
        dy *= clampf(left, 0.0f, 1.0f);
    }
    if (w->phase == APP_GAME_PHASE_PLAY) {
        update_avalanche(game);
    }
    if (w->phase == APP_GAME_PHASE_PLAY && w->rescue != APP_GAME_RESCUE_NONE) {
        game->skier_vx = 0.0f;           /* Tumbling or surfing: no steering, no tracks. */
    } else if (w->phase == APP_GAME_PHASE_PLAY) {
        steer_skier(game);
        if (!w->airborne) {
            push_trail(game);            /* The tracks break while flying. */
        }
    } else {
        update_crash(game, step_ms, dy);
    }
    scroll_trail(game, dy);
    game->spawn_timer_ms -= step_ms;
    if (game->spawn_timer_ms <= 0) {
        spawn_next(game);
    }
    update_jump(game);
    for (int i = 0; i < APP_GAME_MAX_SHOWER; ++i) {
        w->shower[i].pos.y -= dy;        /* Flakes stay with the slope. */
    }
    update_items(game, dy);
    check_outran(game);
    if (w->popup_life > 0.0f) {
        w->popup.y -= dy;
        w->popup_life -= game->dt / POPUP_LIFETIME_S;
    }
    if (w->headline_life > 0.0f) {
        w->headline_life -= game->dt / HEADLINE_LIFETIME_S;
    }
}

const app_game_world_t *app_game_world(app_game_handle_t game)
{
    return game ? &game->world : NULL;
}
