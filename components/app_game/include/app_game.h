// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque Snowline model owned by one loop; no concurrent or ISR access.
 * Lifecycle and timing contracts: ../README.md. */
typedef struct app_game *app_game_handle_t;

typedef enum {
    APP_GAME_OK = 0,
    APP_GAME_INVALID_ARGUMENT,
    APP_GAME_NO_MEMORY,
} app_game_err_t;

typedef struct {
    uint16_t width;    /**< Viewport width in pixels, 1..65535. */
    uint16_t height;   /**< Viewport height in pixels, 1..65535. */
    uint16_t tick_hz;  /**< Fixed update rate in Hz, 1..240. */
    uint32_t seed;     /**< Non-zero RNG seed; identical seeds replay identically. */
} app_game_config_t;

/** Game phases. MENU and OVER wait for a tap; CRASH plays out the fall. */
typedef enum {
    APP_GAME_PHASE_MENU = 0,
    APP_GAME_PHASE_PLAY,
    APP_GAME_PHASE_CRASH,
    APP_GAME_PHASE_OVER,
} app_game_phase_t;

typedef enum {
    APP_GAME_ITEM_TREE = 0,
    APP_GAME_ITEM_RAMP,    /**< Packed-snow ramp; pos is its lip. Riding over it launches a big jump. */
    APP_GAME_ITEM_GATE,    /**< Pair of flags; pos is the left flag. */
    APP_GAME_ITEM_SKIER,   /**< Another skier, slower than you, weaving; hitting one is a crash. */
    APP_GAME_ITEM_DOG,     /**< A dog running across the slope; hitting one makes you stumble. */
} app_game_item_kind_t;

/** Avalanche chase: quiet (counting down), banner, chase, then the front rolls
 * back off the top after the skier outruns it. */
typedef enum {
    APP_GAME_AVALANCHE_NONE = 0,
    APP_GAME_AVALANCHE_WARNING,  /**< Banner shown; the front starts when it ends. */
    APP_GAME_AVALANCHE_CHASE,    /**< The front closes in; survive to outrun it. */
    APP_GAME_AVALANCHE_RECEDING, /**< Outran it: the front rolls back off the top. */
} app_game_avalanche_t;

/** Surf rescue after a crash during a chase: tumble, then ride the wave until
 * JUMP or burial. */
typedef enum {
    APP_GAME_RESCUE_NONE = 0,
    APP_GAME_RESCUE_TUMBLE,
    APP_GAME_RESCUE_WAVE,        /**< JUMP now to be rescued. */
} app_game_rescue_t;

/** Sizes of the fixed pools exposed in app_game_world_t. */
enum {
    APP_GAME_MAX_ITEMS = 40,
    APP_GAME_TRAIL = 40,
    APP_GAME_GATE_WIDTH = 96,   /**< Pixels between the two flags of a gate. */
};

/** Touch targets in pixels, shared by the model and the view: the title-screen
 * TILT, PAD and CH buttons, the HUD pause button and the pause-menu buttons. */
enum {
    APP_GAME_TILT_BUTTON_X = 56,
    APP_GAME_TILT_BUTTON_Y = 254,
    APP_GAME_TILT_BUTTON_W = 134,
    APP_GAME_TILT_BUTTON_H = 36,
    APP_GAME_PAD_BUTTON_X = 200,      /**< Same row and size as the tilt toggle. */
    APP_GAME_CH_BUTTON_X = 344,       /**< Same row, narrower. */
    APP_GAME_CH_BUTTON_W = 80,
    APP_GAME_PAUSE_BUTTON_X = 364,
    APP_GAME_PAUSE_BUTTON_Y = 8,
    APP_GAME_PAUSE_BUTTON_W = 52,
    APP_GAME_PAUSE_BUTTON_H = 42,
    APP_GAME_MENU_BUTTON_X = 130,
    APP_GAME_MENU_BUTTON_W = 220,
    APP_GAME_MENU_BUTTON_H = 44,
    APP_GAME_MENU_RESUME_Y = 150,
    APP_GAME_MENU_TILT_Y = 208,
    APP_GAME_MENU_PAD_Y = 266,
    APP_GAME_MENU_PAD_W = 142,        /**< PAD shares its row with CH. */
    APP_GAME_MENU_CH_X = 280,
    APP_GAME_MENU_CH_W = 70,
    APP_GAME_MENU_QUIT_Y = 324,
    APP_GAME_JUMP_BUTTON_X = 404,     /**< Center of the round JUMP button. */
    APP_GAME_JUMP_BUTTON_Y = 404,
    APP_GAME_JUMP_BUTTON_R = 40,
};

/** Fixed pools and limits for jumps. */
enum {
    APP_GAME_MAX_SHOWER = 32,     /**< Snow shower particles from cleared pines. */
    APP_GAME_MAX_TOUCHES = 2,     /**< One finger steers while another taps JUMP. */
};

/** Controller slots: up to two Virtual Joysticks, P1 and P2. */
enum {
    APP_GAME_MAX_PADS = 2,
};

/** Wi-Fi channels the CH button cycles through, the same as the joystick's. */
enum {
    APP_GAME_DEFAULT_CHANNEL = 1,     /**< 1, then 6, then 11, then 1 again. */
};

/** Radio state of the joystick receiver, shared by every slot. */
typedef enum {
    APP_GAME_RADIO_OFF = 0,       /**< PAD setting off; the radio is not listening. */
    APP_GAME_RADIO_STARTING,      /**< The radio is coming up. */
    APP_GAME_RADIO_LISTENING,     /**< Listening; the slots say who is heard. */
    APP_GAME_RADIO_NO_RADIO,      /**< The radio failed to start. */
} app_game_radio_t;

/** One player slot. A joystick joins with an A press while the title, pause
 * or game over card is up; its slot is kept while it reboots. */
typedef enum {
    APP_GAME_SLOT_EMPTY = 0,      /**< Nobody holds this slot. */
    APP_GAME_SLOT_CONNECTED,      /**< Its joystick's packets are arriving. */
    APP_GAME_SLOT_RESERVED,       /**< Its joystick went silent; the slot waits for it. */
} app_game_slot_status_t;

/** Tandem roles a slot holds this tick (bit flags). P1 steers and P2 jumps;
 * with one of them missing for more than APP_GAME_ROLE_FALLBACK_MS, the other
 * takes both roles until it is back. */
enum {
    APP_GAME_ROLE_STEER = 1U << 0,    /**< The stick steers (once it has moved). */
    APP_GAME_ROLE_JUMP = 1U << 1,     /**< A jumps, spins off a ramp and leaps off the wave. */
    APP_GAME_ROLE_FALLBACK_MS = 1000,
};

/** Latest sample of one slot, already decoded by the caller. */
typedef struct {
    app_game_slot_status_t status;
    float x;                  /**< Stick X, -1..1, right positive; 0 unless connected. */
    bool a_pressed;           /**< A went down since the last sample, even if already released. */
    bool start_pressed;       /**< Same for START. */
} app_game_pad_t;

/** Everything the joystick receiver reported for one tick. */
typedef struct {
    app_game_radio_t radio;
    app_game_pad_t pad[APP_GAME_MAX_PADS];   /**< pad[0] is P1, pad[1] is P2. */
} app_game_inputs_t;

typedef struct {
    float x;      /**< Pixels; anchor is where the object meets the snow. */
    float y;
} app_game_point_t;

typedef struct {
    app_game_point_t pos;
    float vy;                   /**< Pixels per second, positive down. */
    float life;                 /**< Remaining fraction 0..1; 0 means free. */
} app_game_flake_t;

typedef struct {
    app_game_point_t pos;
    app_game_item_kind_t kind;
    bool alive;
    bool passed;            /**< Gate scored or missed; pine, skier or dog already jumped or hit. */
    float vx;               /**< Dog: running speed in px/s, negative runs left. */
    float downhill;         /**< Skier: own speed down the slope, px/s. */
    float center_x;         /**< Skier: middle of the weave. */
    float phase;            /**< Skier: weave phase in radians. */
    int8_t lean;            /**< Skier: -1 left, 0 straight, 1 right. */
    uint8_t variant;        /**< Jacket or coat color index. */
} app_game_item_t;

/** Read-only world view for rendering; valid until the next mutating call. */
typedef struct {
    app_game_phase_t phase;
    uint32_t tick;              /**< Update count, wraps modulo 2^32. */
    uint32_t score;
    uint32_t best;              /**< Best score since creation (not persisted). */
    uint32_t gates;             /**< Gates passed this run. */
    bool paused;
    bool tilt_enabled;          /**< Tilt steers when no finger or controller is used. */
    bool pad_enabled;           /**< PAD setting: listen for Virtual Joysticks. */
    uint8_t channel;            /**< CH setting: Wi-Fi channel 1, 6 or 11, kept until restart. */
    app_game_radio_t radio;
    app_game_slot_status_t slot[APP_GAME_MAX_PADS];   /**< slot[0] is P1. */
    uint8_t role[APP_GAME_MAX_PADS];  /**< APP_GAME_ROLE_* flags each slot holds now. */
    uint16_t joined[APP_GAME_MAX_PADS];   /**< Ticks left to confirm that this slot just joined. */
    app_game_point_t skier;     /**< Feet position; y stays fixed while skiing. */
    int8_t lean;                /**< -1 left, 0 straight, 1 right. */
    app_game_point_t skis;      /**< Flying skis after a crash. */
    float skis_angle;           /**< Degrees. */
    float scroll_speed;         /**< Slope speed in pixels per second. */
    app_game_item_t items[APP_GAME_MAX_ITEMS];
    app_game_point_t trail[APP_GAME_TRAIL];   /**< Ski tracks, oldest first. */
    uint8_t trail_count;
    app_game_point_t popup;     /**< Score label position. */
    float popup_life;           /**< Remaining fraction 0..1; 0 hides it. */
    uint8_t popup_points;       /**< Points behind the label (picks its color). */
    char popup_text[12];        /**< Label text, e.g. "+10". */
    char headline[12];          /**< Big message: "360!", "OUTRAN IT!" or "BURIED!". */
    float headline_life;        /**< Remaining fraction 0..1; 0 hides it. */
    float jump_height;          /**< Pixels above the snow; 0 on the ground. */
    bool airborne;
    bool boosting;              /**< A cleared pine is speeding the run up. */
    bool ramp_air;              /**< In a big jump off a ramp: JUMP spins. */
    bool spinning;              /**< A 360 is under way; landing now is a crash. */
    float spin_angle;           /**< Degrees turned so far in the current spin. */
    uint32_t spins;             /**< 360s landed this run. */
    uint32_t jumps;             /**< JUMP presses acted on this run: jumps, spins, leaps off the wave. */
    bool stumbling;             /**< Tripped over a dog: slower for a moment. */
    app_game_avalanche_t avalanche;
    float avalanche_y;          /**< Screen y of the front's leading edge while it is on screen. */
    float avalanche_left;       /**< Fraction 0..1 of the chase still to survive. */
    uint32_t avalanches;        /**< Avalanches started this run. */
    app_game_rescue_t rescue;
    bool buried;                /**< The run ended under the avalanche. */
    float wobble;               /**< Degrees the stumbling skier rocks by. */
    app_game_flake_t shower[APP_GAME_MAX_SHOWER];
} app_game_world_t;

/** Copy config and create a caller-owned model; arguments must be non-NULL.
 * Width/height/tick_hz must be positive; clears *out_handle on failure.
 * Returns APP_GAME_OK, APP_GAME_INVALID_ARGUMENT or APP_GAME_NO_MEMORY. */
app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle);

/** Free the model and clear the handle. NULL pointer/handle is a no-op. */
void app_game_destroy(app_game_handle_t *handle);

/** Return to the title screen, keeping the best score. NULL is a no-op. */
void app_game_reset(app_game_handle_t handle);
/** Change pause state now (Engine pause and resume controls). NULL is a no-op.
 * Pausing freezes the world. */
void app_game_set_paused(app_game_handle_t handle, bool paused);
/** Pause key: pause a run or resume, at the next app_game_update, once per tick
 * together with START from the joysticks. NULL is a no-op. */
void app_game_toggle_pause(app_game_handle_t handle);
/** Report the primary pointer in pixels (clamped to viewport). Presses start a
 * run from the title, toggle tilt, open the pause menu from the HUD button and
 * pick pause-menu entries; otherwise the skier heads for the last touched x.
 * Toggles act at once; starting, pausing, resuming, quitting and jumping act
 * at the next app_game_update together with every other input of that tick.
 * NULL handle is a no-op. */
void app_game_set_pointer(app_game_handle_t handle, int32_t x, int32_t y, bool pressed);
/** Same as app_game_set_pointer for one of several fingers: `track` is any id
 * that stays stable while the finger is down. The first finger that did not
 * start on a button steers; a press on JUMP jumps and never steers. */
void app_game_set_touch(app_game_handle_t handle, int32_t track, int32_t x, int32_t y, bool pressed);
/** Press JUMP (Space in the simulator), acted on at the next app_game_update:
 * jump if skiing on the ground, start a 360 spin during a ramp jump, or leap
 * off the avalanche during a surf rescue. Several JUMP presses in one tick,
 * from any source, do one thing. */
void app_game_jump(app_game_handle_t handle);
/** Report the latest accelerometer sample in g. The grip held when a run starts
 * (or resumes) counts as level. NULL handle is a no-op. */
void app_game_set_tilt(app_game_handle_t handle, float x_g, float y_g);
/** Enable or disable tilt steering; the title and pause menus also toggle it. */
void app_game_set_tilt_enabled(app_game_handle_t handle, bool enabled);
/** Report what the joystick receiver saw since the previous call, once per
 * tick before app_game_update, which resolves the presses together with the
 * touch presses of that tick, against the phase at the start of the tick:
 * - START from any slot (or the pause button) pauses or resumes, once per tick;
 * - A from any slot starts a run or resumes, and then does nothing else;
 * - otherwise A from the slot holding APP_GAME_ROLE_JUMP jumps, at most once
 *   per tick even with a touch JUMP in the same tick;
 * - the stick of the slot holding APP_GAME_ROLE_STEER steers once it has left
 *   the dead zone, so a joystick used only for buttons never takes steering
 *   from tilt. A finger still wins.
 * Without PAD this is a no-op, as is a NULL handle or inputs. */
void app_game_set_inputs(app_game_handle_t handle, const app_game_inputs_t *inputs);
/** Turn the PAD setting on or off; the title and pause menus also toggle it. */
void app_game_set_pad_enabled(app_game_handle_t handle, bool enabled);
/** Move the CH setting to the next channel: 1, 6, 11, then 1 again. The CH
 * button on the title and pause menus does the same. NULL is a no-op. */
void app_game_next_channel(app_game_handle_t handle);
/** Resolve the presses reported since the previous tick, then advance one
 * fixed tick unless paused. NULL is a no-op; no rendering. */
void app_game_update(app_game_handle_t handle);
/** Borrow the world for drawing or inspection; NULL handle returns NULL. */
const app_game_world_t *app_game_world(app_game_handle_t handle);

#ifdef __cplusplus
}
#endif
