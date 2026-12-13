// SPDX-License-Identifier: MIT
/* Snowline drawing: vector primitives only, no texture assets. Everything is
 * read from the model's world view; nothing here changes game state. */
#include <math.h>
#include <stdbool.h>
#include "private/game_view.h"
#include "raylib_lite_raylib.h"

#define HUD_HEIGHT       56
#define HUD_INSET_X      56    /* Clear of the panel's rounded corners. */
#define MAX_DRAWABLES    (APP_GAME_MAX_ITEMS + 1)
/* Title card and pause panel, centered on the 480 x 480 screen. */
#define CARD_Y           90
#define CARD_H           300
#define PANEL_Y          90
#define PANEL_H          300
#define PANEL_PAD_H      372   /* Taller pause panel with the joystick lines under QUIT. */
#define PAD_CHIP_X       308   /* P1 and P2 chips in the HUD, left of the pause button. */
#define PAD_CHIP_W       24
#define PAD_CHIP_GAP     3
#define GATES_X          210
#define GATES_PAD_X      188   /* Moved left to make room for the chips. */
#define PAD_TEXT         16    /* Font size of the joystick lines on the cards. */

static const Color SNOW_TOP    = {238, 245, 252, 255};
static const Color SNOW_LOW    = {212, 227, 244, 255};
static const Color SHADOW      = {150, 175, 205, 110};
static const Color TRACK       = {176, 196, 222, 255};
static const Color PINE        = {34, 110, 74, 255};
static const Color PINE_DARK   = {22, 82, 56, 255};
static const Color TRUNK       = {110, 74, 46, 255};
static const Color FROST       = {250, 252, 255, 255};
static const Color RAMP_TOP    = {214, 228, 246, 255};
static const Color RAMP_SIDE   = {160, 186, 222, 255};
static const Color RAMP_GROOVE = {188, 206, 232, 255};
static const Color RAMP_EDGE   = {96, 126, 172, 255};
static const Color RAMP_MARK   = {255, 128, 32, 255};
static const Color FLAG_RED    = {226, 58, 64, 255};
static const Color FLAG_BLUE   = {40, 96, 214, 255};
static const Color POLE        = {60, 60, 72, 255};
static const Color JACKET      = {236, 70, 58, 255};
static const Color PANTS       = {38, 52, 92, 255};
static const Color SKIN        = {246, 196, 150, 255};
static const Color HAT         = {255, 196, 32, 255};
static const Color SKI         = {30, 30, 40, 255};
/* Other skiers' jackets and hats, and the dogs' coats. */
static const Color NPC_JACKET[4] = {{32, 164, 176, 255}, {132, 84, 204, 255}, {64, 172, 84, 255}, {250, 142, 40, 255}};
static const Color NPC_HAT[4]    = {{250, 250, 250, 255}, {255, 120, 170, 255}, {30, 44, 90, 255}, {226, 58, 64, 255}};
static const Color DOG_COAT[2]   = {{146, 94, 52, 255}, {44, 40, 46, 255}};
static const Color DOG_DARK[2]   = {{102, 62, 34, 255}, {20, 18, 22, 255}};
static const Color DOG_NOSE      = {20, 20, 20, 255};
static const Color AVAL_BODY   = {244, 248, 255, 255};
static const Color AVAL_DEEP   = {206, 220, 242, 255};
static const Color AVAL_SHADE  = {150, 174, 214, 255};
static const Color AVAL_DARK   = {170, 190, 224, 255};
static const Color NAVY        = {18, 34, 64, 255};
static const Color TEXT_MAIN   = {255, 255, 255, 255};
static const Color TEXT_ACCENT = {255, 208, 64, 255};
static const Color SHADE       = {0, 0, 0, 120};
static const Color PAD_ON      = {80, 220, 120, 255};

typedef struct {
    float y;
    const app_game_item_t *item;   /* NULL marks the skier. */
} drawable_t;

/* Draw a filled triangle regardless of vertex order. */
static void tri(Vector2 a, Vector2 b, Vector2 c, Color color)
{
    const float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (cross > 0.0f) {
        DrawTriangle(a, c, b, color);
    } else {
        DrawTriangle(a, b, c, color);
    }
}

static void text_centered(const char *text, int y, int size, Color color, int width)
{
    DrawText(text, (width - MeasureText(text, size)) / 2, y, size, color);
}

static void draw_slope(const app_game_world_t *w, int width, int height)
{
    DrawRectangleGradientV(0, 0, width, height, SNOW_TOP, SNOW_LOW);
    /* Ski tracks: two thin lines behind the skier. */
    for (int i = 1; i < w->trail_count; ++i) {
        const app_game_point_t a = w->trail[i - 1], b = w->trail[i];
        DrawLine((int)a.x - 3, (int)a.y, (int)b.x - 3, (int)b.y, TRACK);
        DrawLine((int)a.x + 3, (int)a.y, (int)b.x + 3, (int)b.y, TRACK);
    }
}

static void draw_tree(float x, float y)
{
    DrawEllipse((int)x + 4, (int)y + 1, 12.0f, 4.0f, SHADOW);
    DrawRectangle((int)x - 2, (int)y - 6, 5, 7, TRUNK);
    tri((Vector2){x - 14, y - 6}, (Vector2){x + 14, y - 6}, (Vector2){x, y - 22}, PINE_DARK);
    tri((Vector2){x - 11, y - 15}, (Vector2){x + 11, y - 15}, (Vector2){x, y - 30}, PINE);
    tri((Vector2){x - 8, y - 23}, (Vector2){x + 8, y - 23}, (Vector2){x, y - 37}, PINE);
    tri((Vector2){x - 3, y - 33}, (Vector2){x + 3, y - 33}, (Vector2){x, y - 37}, FROST);
    DrawLine((int)x - 9, (int)y - 16, (int)x - 3, (int)y - 18, FROST);
}

static void draw_flag(float x, float y, Color color, bool facing_right)
{
    DrawEllipse((int)x + 2, (int)y + 1, 5.0f, 2.0f, SHADOW);
    DrawLineEx((Vector2){x, y}, (Vector2){x, y - 26}, 2.0f, POLE);
    const float dir = facing_right ? 1.0f : -1.0f;
    tri((Vector2){x, y - 26}, (Vector2){x, y - 15}, (Vector2){x + 13.0f * dir, y - 22}, color);
}

/* A wedge of packed snow seen from above: narrow where it starts, wide at the
 * lip (the anchor), a shaded right flank, groomed grooves and a drop shadow
 * under the lip. */
static void draw_ramp(float x, float y)
{
    DrawEllipse((int)x + 4, (int)y + 5, 30.0f, 6.0f, SHADOW);
    const Vector2 tl = {x - 15, y - 28}, tr = {x + 15, y - 28}, bl = {x - 25, y}, br = {x + 25, y};
    tri(tl, tr, br, RAMP_TOP);
    tri(tl, br, bl, RAMP_TOP);
    tri((Vector2){x + 8, y - 28}, tr, br, RAMP_SIDE);
    tri((Vector2){x + 8, y - 28}, br, (Vector2){x + 14, y}, RAMP_SIDE);
    DrawLine((int)x - 7, (int)y - 25, (int)x - 10, (int)y - 4, RAMP_GROOVE);
    DrawLine((int)x, (int)y - 25, (int)x, (int)y - 4, RAMP_GROOVE);
    DrawLineEx(tl, bl, 2.0f, RAMP_EDGE);
    DrawLineEx(tr, br, 2.0f, RAMP_EDGE);
    DrawLineEx(tl, tr, 1.0f, RAMP_EDGE);
    DrawLineEx(bl, br, 4.0f, FROST);
    DrawLineEx((Vector2){x - 24, y + 3}, (Vector2){x + 24, y + 3}, 2.0f, RAMP_EDGE);
    /* Orange marker sticks at the corners of the lip. */
    DrawLineEx((Vector2){x - 27, y + 1}, (Vector2){x - 27, y - 12}, 2.0f, RAMP_MARK);
    DrawLineEx((Vector2){x + 27, y + 1}, (Vector2){x + 27, y - 12}, 2.0f, RAMP_MARK);
}

static void draw_figure(float x, float y, int lean, float angle, Color jacket, Color hat);

/* A small dog seen from the side, running along vx: four legs in a gallop,
 * a tail that wags, and an ear that flops. `t` drives the animation. */
static void draw_dog(const app_game_item_t *dog, uint32_t t)
{
    const float x = dog->pos.x, y = dog->pos.y;
    const float dir = dog->vx < 0.0f ? -1.0f : 1.0f;
    const Color coat = DOG_COAT[dog->variant % 2U], dark = DOG_DARK[dog->variant % 2U];
    const float stride = (t / 3U) % 2U ? 3.0f : -3.0f;
    DrawEllipse((int)x, (int)y + 1, 11.0f, 3.0f, SHADOW);
    DrawLineEx((Vector2){x + 5 * dir, y - 6}, (Vector2){x + (5 + stride) * dir, y}, 2.0f, dark);
    DrawLineEx((Vector2){x - 5 * dir, y - 6}, (Vector2){x - (5 + stride) * dir, y}, 2.0f, dark);
    DrawLineEx((Vector2){x + 3 * dir, y - 6}, (Vector2){x + (3 - stride) * dir, y}, 2.0f, coat);
    DrawLineEx((Vector2){x - 7 * dir, y - 6}, (Vector2){x - (7 - stride) * dir, y}, 2.0f, coat);
    DrawEllipse((int)x, (int)y - 7, 9.0f, 4.0f, coat);
    const float wag = (t / 2U) % 2U ? -4.0f : 2.0f;
    DrawLineEx((Vector2){x - 8 * dir, y - 8}, (Vector2){x - 13 * dir, y - 13 + wag}, 2.0f, coat);
    DrawCircle((int)(x + 9 * dir), (int)y - 11, 4.0f, coat);
    DrawEllipse((int)(x + 13 * dir), (int)y - 10, 3.0f, 2.0f, coat);
    DrawCircle((int)(x + 16 * dir), (int)y - 10, 1.0f, DOG_NOSE);
    tri((Vector2){x + 7 * dir, y - 14}, (Vector2){x + 10 * dir, y - 14}, (Vector2){x + 6 * dir, y - 8}, dark);
    DrawPixel((int)(x + 10 * dir), (int)y - 12, DOG_NOSE);
}

static void draw_item(const app_game_item_t *item, uint32_t tick)
{
    const float x = item->pos.x, y = item->pos.y;
    switch (item->kind) {
    case APP_GAME_ITEM_TREE:
        draw_tree(x, y);
        break;
    case APP_GAME_ITEM_RAMP:
        draw_ramp(x, y);
        break;
    case APP_GAME_ITEM_SKIER:
        DrawEllipse((int)x + 3, (int)y + 2, 10.0f, 3.0f, SHADOW);
        draw_figure(x, y, item->lean, 0.0f, NPC_JACKET[item->variant % 4U], NPC_HAT[item->variant % 4U]);
        break;
    case APP_GAME_ITEM_DOG:
        draw_dog(item, tick);
        break;
    case APP_GAME_ITEM_GATE:
    default:
        draw_flag(x, y, FLAG_RED, true);
        draw_flag(x + (float)APP_GAME_GATE_WIDTH, y, FLAG_BLUE, false);
        break;
    }
}

/* A skier's body, rotated by `angle` degrees about its middle (a 360 spin or
 * a stumble). Offsets are from the feet, as in the upright pose. */
typedef struct {
    float x, y;           /* Pivot. */
    float c, s;           /* Cosine and sine of the angle. */
} pose_t;

static Vector2 at(const pose_t *p, float dx, float dy)
{
    dy += 12.0f;          /* Offsets are from the feet; the pivot is 12 px higher. */
    return (Vector2){p->x + dx * p->c - dy * p->s, p->y + dx * p->s + dy * p->c};
}

static void box(const pose_t *p, float x0, float y0, float w, float h, Color color)
{
    const Vector2 a = at(p, x0, y0), b = at(p, x0 + w, y0), c = at(p, x0 + w, y0 + h), d = at(p, x0, y0 + h);
    tri(a, b, c, color);
    tri(a, c, d, color);
}

/* Skier seen from behind, heading down the slope; lean angles the skis. */
static void draw_figure(float x, float y, int lean, float angle, Color jacket, Color hat)
{
    const float r = angle * 3.14159265f / 180.0f;
    const pose_t p = {x, y - 12.0f, cosf(r), sinf(r)};
    const float slant = 7.0f * (float)lean;
    DrawLineEx(at(&p, -4 - slant * 0.5f, -7), at(&p, -4 + slant, 8), 3.0f, SKI);
    DrawLineEx(at(&p, 4 - slant * 0.5f, -7), at(&p, 4 + slant, 8), 3.0f, SKI);
    DrawLineV(at(&p, -9, -16), at(&p, -12 + slant, 2), POLE);
    DrawLineV(at(&p, 9, -16), at(&p, 12 + slant, 2), POLE);
    box(&p, -5, -9, 10, 7, PANTS);
    if (angle == 0.0f) {
        DrawRectangleRounded((Rectangle){x - 7, y - 21, 14, 13}, 0.4f, 4, jacket);
    } else {
        box(&p, -7, -21, 14, 13, jacket);
    }
    const Vector2 head = at(&p, 0, -25), cap = at(&p, 0, -28);
    DrawCircle((int)head.x, (int)head.y, 5.0f, SKIN);
    DrawCircle((int)cap.x, (int)cap.y, 4.0f, hat);
}

static void draw_skier(const app_game_world_t *w)
{
    if (w->rescue == APP_GAME_RESCUE_TUMBLE) {
        draw_figure(w->skier.x, w->skier.y, 0, (float)(w->tick % 12U) * 30.0f, JACKET, HAT);
        return;
    }
    if (w->rescue == APP_GAME_RESCUE_WAVE) {
        /* Riding the crest: lifted onto the snow, leaning to keep balance. */
        const float rock = 12.0f * sinf((float)w->tick * 0.5f);
        draw_figure(w->skier.x, w->avalanche_y - 6.0f, (w->tick / 6U) % 2U ? 1 : -1, rock, JACKET, HAT);
        return;
    }
    /* In the air the shadow stays on the snow, shrinking with height. */
    const float h = w->jump_height;
    DrawEllipse((int)w->skier.x + 3, (int)w->skier.y + 2, fmaxf(4.0f, 10.0f - h * 0.12f), 3.0f, SHADOW);
    draw_figure(w->skier.x, w->skier.y - h, w->spinning ? 0 : w->lean, w->spin_angle + w->wobble, JACKET, HAT);
}

static void draw_crash(const app_game_world_t *w)
{
    const float x = w->skier.x, y = w->skier.y;
    DrawEllipse((int)x, (int)y - 4, 14.0f, 6.0f, FROST);
    DrawRectangleRounded((Rectangle){x - 10, y - 9, 16, 10}, 0.4f, 4, JACKET);
    DrawCircle((int)x + 9, (int)y - 5, 5.0f, SKIN);
    DrawCircle((int)x + 11, (int)y - 8, 3.5f, HAT);
    const Rectangle ski = {w->skis.x, w->skis.y, 22.0f, 3.0f};
    DrawRectanglePro(ski, (Vector2){11.0f, 1.5f}, w->skis_angle, SKI);
    DrawRectanglePro(ski, (Vector2){11.0f, 1.5f}, w->skis_angle + 35.0f, SKI);
}

/* Painter's order: anything lower on screen is closer and drawn later. */
static void draw_actors(const app_game_world_t *w)
{
    drawable_t list[MAX_DRAWABLES];
    int count = 0;
    for (int i = 0; i < APP_GAME_MAX_ITEMS; ++i) {
        if (w->items[i].alive) {
            list[count++] = (drawable_t){w->items[i].pos.y, &w->items[i]};
        }
    }
    /* A skier in a surf rescue is drawn later, over the avalanche. */
    const bool skiing = w->phase == APP_GAME_PHASE_PLAY && w->rescue == APP_GAME_RESCUE_NONE;
    if (skiing) {
        list[count++] = (drawable_t){w->skier.y, NULL};
    }
    for (int i = 1; i < count; ++i) {
        const drawable_t key = list[i];
        int j = i - 1;
        while (j >= 0 && list[j].y > key.y) {
            list[j + 1] = list[j];
            --j;
        }
        list[j + 1] = key;
    }
    for (int i = 0; i < count; ++i) {
        if (list[i].item) {
            draw_item(list[i].item, w->tick);
        } else {
            draw_skier(w);
        }
    }
    if (w->phase == APP_GAME_PHASE_CRASH || w->phase == APP_GAME_PHASE_OVER) {
        draw_crash(w);
    }
}

/* Score and trick labels; drawn above the avalanche so they stay readable. */
static void draw_popup(const app_game_world_t *w, int width)
{
    if (w->popup_life <= 0.0f) {
        return;
    }
    const Color color = w->popup_points == 10U ? FLAG_RED : PINE;
    const int half = MeasureText(w->popup_text, 20) / 2;
    const int x = (int)fminf(fmaxf(w->popup.x, (float)(HUD_INSET_X + half)), (float)(width - HUD_INSET_X - half));
    DrawText(w->popup_text, x - half, (int)w->popup.y, 20, Fade(color, fminf(1.0f, w->popup_life * 1.5f)));
}

/* Big messages, centered under the HUD in a pill. */
static void draw_headline(const app_game_world_t *w, int width)
{
    if (w->headline_life <= 0.0f || w->phase == APP_GAME_PHASE_OVER) {
        return;
    }
    const float a = fminf(1.0f, w->headline_life * 2.0f);
    const int tw = MeasureText(w->headline, 30);
    const Color ink = w->buried ? FLAG_RED : (w->headline[0] == '3' ? TEXT_MAIN : TEXT_ACCENT);
    DrawRectangleRounded((Rectangle){(float)(width - tw) / 2.0f - 16.0f, 70.0f, (float)tw + 32.0f, 42.0f}, 0.5f, 8,
                         Fade(w->headline[0] == '3' ? FLAG_BLUE : NAVY, 0.9f * a));
    DrawText(w->headline, (width - tw) / 2, 76, 30, Fade(ink, a));
}

/* The avalanche: a wall of snow down to the leading edge, with a row of puffs
 * rolling along it, a second darker row behind, and chunks tumbling ahead. */
static void draw_avalanche(const app_game_world_t *w, int width)
{
    const bool on = w->avalanche == APP_GAME_AVALANCHE_CHASE || w->avalanche == APP_GAME_AVALANCHE_RECEDING;
    if (!on || w->avalanche_y < -30.0f) {
        return;
    }
    const float edge = w->avalanche_y;
    const float t = (float)w->tick;
    if (edge > 0.0f) {
        DrawRectangleGradientV(0, 0, width, (int)edge, AVAL_DARK, AVAL_DEEP);
        /* Streaks of snow pouring down inside the wall. */
        for (int i = 0; i < width / 24; ++i) {
            const int x = i * 24 + (int)((w->tick * 3U + (uint32_t)i * 7U) % 24U);
            const int top = (int)((w->tick * 6U + (uint32_t)i * 37U) % 60U);
            DrawLine(x, top, x - 4, top + 26, Fade(AVAL_BODY, 0.8f));
        }
    }
    const int roll = (int)(w->tick * 2U % 30U);
    for (int i = -1; i <= width / 30 + 1; ++i) {
        const float x = (float)(i * 30 + roll);
        const float r = 18.0f + 6.0f * sinf((float)i * 1.7f + t * 0.21f);
        const float back = edge - 18.0f + 4.0f * sinf((float)i * 2.3f + t * 0.17f);
        DrawCircle((int)x + 15, (int)back, r * 0.9f, AVAL_DEEP);
        const float y = edge - 4.0f + 5.0f * sinf((float)i + t * 0.25f);
        DrawCircle((int)x + 3, (int)y + 5, r, AVAL_SHADE);
        DrawCircle((int)x, (int)y, r, AVAL_BODY);
        DrawCircle((int)x - (int)(r * 0.35f), (int)(y - r * 0.35f), r * 0.35f, FROST);
    }
    for (int i = 0; i < 9; ++i) {
        const float x = (float)((i * 53 + (int)(t * 3.0f)) % width);
        const float hop = fabsf(sinf(t * 0.3f + (float)i * 1.3f));
        DrawCircle((int)x, (int)(edge + 14.0f + 10.0f * hop), 3.0f + (float)(i % 3), AVAL_BODY);
    }
}

/* Two seconds of warning under the HUD, blinking. */
static void draw_avalanche_banner(const app_game_world_t *w, int width)
{
    if (w->avalanche != APP_GAME_AVALANCHE_WARNING || (w->tick / 8U) % 4U == 3U) {
        return;
    }
    DrawRectangleRounded((Rectangle){66.0f, 68.0f, (float)width - 132.0f, 66.0f}, 0.3f, 8, Fade(NAVY, 0.92f));
    text_centered("AVALANCHE!", 76, 30, FLAG_RED, width);
    text_centered("JUMP PINES TO SPEED UP!", 108, 18, TEXT_MAIN, width);
}

static void draw_shower(const app_game_world_t *w)
{
    for (int i = 0; i < APP_GAME_MAX_SHOWER; ++i) {
        const app_game_flake_t *f = &w->shower[i];
        if (f->life > 0.0f) {
            DrawCircle((int)f->pos.x, (int)f->pos.y, 2.0f, Fade(FROST, f->life));
        }
    }
}

/* Speed lines streaming uphill from the skier while a boost lasts. */
static void draw_boost(const app_game_world_t *w)
{
    if (!w->boosting || w->phase != APP_GAME_PHASE_PLAY) {
        return;
    }
    const int x = (int)w->skier.x, y = (int)(w->skier.y - w->jump_height);
    const int phase = (int)(w->tick % 6U) * 3;
    for (int i = -1; i <= 1; ++i) {
        DrawLine(x + i * 9, y - 34 - phase, x + i * 9, y - 54 - phase, Fade(TRACK, 0.9f));
    }
}

/* Round JUMP button, bottom right: a ski under a double up-chevron and a label. */
static void draw_jump_button(const app_game_world_t *w)
{
    const int cx = APP_GAME_JUMP_BUTTON_X, cy = APP_GAME_JUMP_BUTTON_Y;
    const float r = (float)APP_GAME_JUMP_BUTTON_R;
    /* Off a ramp the button turns into SPIN until a spin starts. */
    const bool spin = w->ramp_air && !w->spinning;
    /* On the wave it flashes JUMP! until the skier leaps off. */
    const bool surf = w->rescue == APP_GAME_RESCUE_WAVE;
    const bool idle = (w->airborne && !spin) || w->rescue == APP_GAME_RESCUE_TUMBLE;
    const Color ink = idle ? Fade(TEXT_MAIN, 0.45f) : TEXT_MAIN;
    const Color fill = surf ? ((w->tick / 4U) % 2U ? FLAG_RED : Fade(TEXT_ACCENT, 0.95f)) :
                       (spin ? Fade(FLAG_BLUE, 0.92f) : Fade(NAVY, idle ? 0.6f : 0.88f));
    DrawCircle(cx, cy + 3, r, Fade(NAVY, 0.35f));
    DrawCircle(cx, cy, r + (surf ? 4.0f : 0.0f), fill);
    DrawCircleLines(cx, cy, r - 2.0f, Fade(TEXT_ACCENT, idle ? 0.4f : 0.9f));
    for (int i = 0; i < 2; ++i) {
        const float y = (float)cy - 20.0f + 9.0f * (float)i;
        DrawLineEx((Vector2){(float)cx - 11, y + 8}, (Vector2){(float)cx, y}, 3.0f, i ? ink : Fade(ink, 0.6f));
        DrawLineEx((Vector2){(float)cx, y}, (Vector2){(float)cx + 11, y + 8}, 3.0f, i ? ink : Fade(ink, 0.6f));
    }
    DrawLineEx((Vector2){(float)cx - 14, (float)cy + 4}, (Vector2){(float)cx + 14, (float)cy + 4}, 3.0f, TEXT_ACCENT);
    const char *label = surf ? "JUMP!" : (spin ? "SPIN" : "JUMP");
    DrawText(label, cx - MeasureText(label, 12) / 2, cy + 13, 12, ink);
    if (w->pad_enabled && (w->role[1] & APP_GAME_ROLE_JUMP) && w->slot[1] == APP_GAME_SLOT_CONNECTED) {
        /* Tandem: tell the players whose A this button belongs to. */
        DrawRectangleRounded((Rectangle){(float)cx - 52, (float)cy - 46, 28.0f, 18.0f}, 0.4f, 6, PAD_ON);
        DrawText("P2", cx - 46, cy - 43, 12, NAVY);
    }
}

/* Reconnecting slots blink, about twice a second. */
static bool blink_on(const app_game_world_t *w)
{
    return (w->tick / 8U) % 2U == 0U;
}

/* HUD marker for one slot: filled while connected, a blinking outline while
 * its joystick reconnects, a faint outline when nobody holds it. */
static void draw_pad_chip(const app_game_world_t *w, int slot, int x, int y)
{
    const Rectangle r = {(float)x, (float)y, (float)PAD_CHIP_W, 20.0f};
    const char *label = slot == 0 ? "P1" : "P2";
    const int tx = x + (PAD_CHIP_W - MeasureText(label, 12)) / 2;
    switch (w->slot[slot]) {
    case APP_GAME_SLOT_CONNECTED:
        DrawRectangleRounded(r, 0.4f, 6, PAD_ON);
        DrawText(label, tx, y + 4, 12, NAVY);
        break;
    case APP_GAME_SLOT_RESERVED:
        DrawRectangleRoundedLines(r, 0.4f, 6, blink_on(w) ? TEXT_ACCENT : Fade(TEXT_ACCENT, 0.3f));
        DrawText(label, tx, y + 4, 12, TEXT_ACCENT);
        break;
    case APP_GAME_SLOT_EMPTY:
    default:
        DrawRectangleRoundedLines(r, 0.4f, 6, Fade(TEXT_MAIN, 0.25f));
        DrawText(label, tx, y + 4, 12, Fade(TEXT_MAIN, 0.35f));
        break;
    }
}

static void draw_hud(const app_game_world_t *w, int width)
{
    DrawRectangle(0, 0, width, HUD_HEIGHT, Fade(NAVY, 0.9f));
    if (w->avalanche == APP_GAME_AVALANCHE_CHASE) {
        /* Time left to outrun the front. */
        const float span = (float)(width - 2 * HUD_INSET_X);
        DrawRectangle(HUD_INSET_X, HUD_HEIGHT - 8, (int)span, 4, Fade(TEXT_MAIN, 0.2f));
        DrawRectangle(HUD_INSET_X, HUD_HEIGHT - 8, (int)(span * w->avalanche_left), 4, FLAG_RED);
    }
    DrawText(TextFormat("SCORE %lu", (unsigned long)w->score), HUD_INSET_X, 20, 20, TEXT_MAIN);
    DrawText(TextFormat("GATES %lu", (unsigned long)w->gates), w->pad_enabled ? GATES_PAD_X : GATES_X, 20, 20,
             TEXT_ACCENT);
    for (int i = 0; w->pad_enabled && i < APP_GAME_MAX_PADS; ++i) {
        draw_pad_chip(w, i, PAD_CHIP_X + i * (PAD_CHIP_W + PAD_CHIP_GAP), 18);
    }
    /* Pause button: two bars in a rounded chip. */
    const Rectangle chip = {(float)APP_GAME_PAUSE_BUTTON_X, (float)APP_GAME_PAUSE_BUTTON_Y,
                            (float)APP_GAME_PAUSE_BUTTON_W, (float)APP_GAME_PAUSE_BUTTON_H};
    DrawRectangleRounded(chip, 0.4f, 8, Fade(TEXT_MAIN, w->paused ? 0.35f : 0.18f));
    const int bar_x = APP_GAME_PAUSE_BUTTON_X + APP_GAME_PAUSE_BUTTON_W / 2;
    const int bar_y = APP_GAME_PAUSE_BUTTON_Y + 11;
    DrawRectangle(bar_x - 9, bar_y, 6, 20, TEXT_MAIN);
    DrawRectangle(bar_x + 3, bar_y, 6, 20, TEXT_MAIN);
}

/* What one slot shows on the cards: who holds it and what they do. */
static const char *slot_text(const app_game_world_t *w, int slot)
{
    const bool p1 = slot == 0;
    switch (w->slot[slot]) {
    case APP_GAME_SLOT_CONNECTED:
        switch (w->role[slot]) {
        case APP_GAME_ROLE_STEER | APP_GAME_ROLE_JUMP: return p1 ? "P1 steers+jumps" : "P2 steers+jumps";
        case APP_GAME_ROLE_JUMP: return p1 ? "P1 jumps" : "P2 jumps";
        case APP_GAME_ROLE_STEER: return p1 ? "P1 steers" : "P2 steers";
        default: return p1 ? "P1 ready" : "P2 ready";
        }
    case APP_GAME_SLOT_RESERVED: return p1 ? "P1 reconnecting..." : "P2 reconnecting...";
    case APP_GAME_SLOT_EMPTY:
    default: return p1 ? "P1 open" : "P2 open";
    }
}

/* One slot line, a status dot then the text, centered on cx. */
static void draw_slot_line(const app_game_world_t *w, int slot, int cx, int y)
{
    const char *text = slot_text(w, slot);
    const int text_w = MeasureText(text, PAD_TEXT);
    const int x = cx - (text_w + 16) / 2;
    const float dot_x = (float)x + 5.0f, dot_y = (float)y + 8.0f;
    Color ink = Fade(TEXT_MAIN, 0.55f);
    if (w->slot[slot] == APP_GAME_SLOT_CONNECTED) {
        ink = PAD_ON;
        DrawCircle((int)dot_x, (int)dot_y, 5.0f, PAD_ON);
    } else if (w->slot[slot] == APP_GAME_SLOT_RESERVED) {
        ink = TEXT_ACCENT;
        DrawCircleLines((int)dot_x, (int)dot_y, 5.0f, blink_on(w) ? TEXT_ACCENT : Fade(TEXT_ACCENT, 0.3f));
    } else {
        DrawCircleLines((int)dot_x, (int)dot_y, 5.0f, ink);
    }
    DrawText(text, x + 16, y, PAD_TEXT, ink);
}

/* The line under the slots: a confirmation right after a join, else which
 * role the next A press claims, else what another A does. `next` is what A
 * does on this card ("ski", "ski again", "resume"). */
static const char *claim_text(const app_game_world_t *w, const char *next)
{
    if (w->radio == APP_GAME_RADIO_STARTING) {
        return TextFormat("Starting radio on CH %u...", (unsigned)w->channel);
    }
    if (w->radio == APP_GAME_RADIO_NO_RADIO) {
        return "Radio unavailable";
    }
    if (w->joined[1] > 0U) {
        return TextFormat("P2 joined: you jump! A again to %s", next);
    }
    if (w->joined[0] > 0U) {
        return TextFormat("P1 joined: you steer! A again to %s", next);
    }
    if (w->slot[0] == APP_GAME_SLOT_EMPTY) {
        return "P1: press A on a joystick to join";
    }
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        if (w->slot[i] == APP_GAME_SLOT_RESERVED) {
            return TextFormat("P%d's place is kept 10 s. A to %s", i + 1, next);
        }
    }
    if (w->slot[1] == APP_GAME_SLOT_EMPTY) {
        return "P2: press A to jump";
    }
    return TextFormat("Both in! A to %s", next);
}

static bool any_slot_taken(const app_game_world_t *w)
{
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        if (w->slot[i] != APP_GAME_SLOT_EMPTY) {
            return true;
        }
    }
    return false;
}

static bool any_slot_connected(const app_game_world_t *w)
{
    for (int i = 0; i < APP_GAME_MAX_PADS; ++i) {
        if (w->slot[i] == APP_GAME_SLOT_CONNECTED) {
            return true;
        }
    }
    return false;
}

static void draw_button(int x, int y, int w, const char *label, Color fill, Color ink)
{
    const Rectangle r = {(float)x, (float)y, (float)w, (float)APP_GAME_MENU_BUTTON_H};
    DrawRectangleRounded(r, 0.5f, 8, fill);
    DrawText(label, x + (w - MeasureText(label, 20)) / 2, y + 12, 20, ink);
}

static void draw_menu_button(int y, const char *label, Color fill, Color ink)
{
    draw_button(APP_GAME_MENU_BUTTON_X, y, APP_GAME_MENU_BUTTON_W, label, fill, ink);
}

static const char *channel_label(const app_game_world_t *w)
{
    return TextFormat("CH %u", (unsigned)w->channel);
}

static void draw_pause_menu(const app_game_world_t *w, int width, int height)
{
    DrawRectangle(0, HUD_HEIGHT, width, height - HUD_HEIGHT, SHADE);
    const float panel_h = (float)(w->pad_enabled ? PANEL_PAD_H : PANEL_H);
    DrawRectangleRounded((Rectangle){100.0f, (float)PANEL_Y, 280.0f, panel_h}, 0.15f, 8, Fade(NAVY, 0.92f));
    text_centered("PAUSED", PANEL_Y + 14, 32, TEXT_MAIN, width);
    draw_menu_button(APP_GAME_MENU_RESUME_Y, "RESUME", TEXT_ACCENT, NAVY);
    draw_menu_button(APP_GAME_MENU_TILT_Y, w->tilt_enabled ? "TILT: ON" : "TILT: OFF",
                     Fade(TEXT_MAIN, 0.25f), TEXT_MAIN);
    draw_button(APP_GAME_MENU_BUTTON_X, APP_GAME_MENU_PAD_Y, APP_GAME_MENU_PAD_W,
                w->pad_enabled ? "PAD: ON" : "PAD: OFF", Fade(TEXT_MAIN, 0.25f), TEXT_MAIN);
    draw_button(APP_GAME_MENU_CH_X, APP_GAME_MENU_PAD_Y, APP_GAME_MENU_CH_W, channel_label(w),
                Fade(TEXT_MAIN, 0.25f), TEXT_MAIN);
    draw_menu_button(APP_GAME_MENU_QUIT_Y, "QUIT TO MENU", Fade(FLAG_RED, 0.9f), TEXT_MAIN);
    if (w->pad_enabled) {
        const int y = APP_GAME_MENU_QUIT_Y + APP_GAME_MENU_BUTTON_H + 8;
        draw_slot_line(w, 0, width / 2, y);
        draw_slot_line(w, 1, width / 2, y + 20);
        const char *claim = claim_text(w, "resume");
        /* The panel is narrow: a long confirmation drops to a smaller font. */
        const int size = MeasureText(claim, PAD_TEXT) > 264 ? 12 : PAD_TEXT;
        text_centered(claim, y + 42, size, TEXT_ACCENT, width);
        if (any_slot_taken(w)) {
            text_centered("Hold SELECT 1 s to leave", y + 62, 12, Fade(TEXT_MAIN, 0.7f), width);
        }
    }
}

static void draw_toggle(int x, int w, const char *label, bool on)
{
    const Rectangle r = {(float)x, (float)APP_GAME_TILT_BUTTON_Y, (float)w, (float)APP_GAME_TILT_BUTTON_H};
    DrawRectangleRounded(r, 0.5f, 8, on ? TEXT_ACCENT : Fade(TEXT_MAIN, 0.25f));
    DrawText(label, x + (w - MeasureText(label, 20)) / 2, APP_GAME_TILT_BUTTON_Y + 8, 20, on ? NAVY : TEXT_MAIN);
}

static void draw_title_card(const app_game_world_t *w, int width, int height)
{
    DrawRectangle(0, 0, width, height, Fade(NAVY, 0.15f));
    DrawRectangleRounded((Rectangle){40.0f, (float)CARD_Y, (float)width - 80.0f, (float)CARD_H}, 0.2f, 8, Fade(NAVY, 0.88f));

    const bool over = w->phase == APP_GAME_PHASE_OVER;
    text_centered(over ? (w->buried ? "BURIED!" : "CRASHED!") : "SNOWLINE", CARD_Y + 18, 48,
                  over ? FLAG_RED : TEXT_MAIN, width);
    if (over) {
        text_centered(TextFormat("SCORE %lu  GATES %lu", (unsigned long)w->score, (unsigned long)w->gates),
                      CARD_Y + 82, 24, TEXT_MAIN, width);
    } else {
        text_centered(w->tilt_enabled ? "Tilt or drag to steer." : "Drag to steer the skier.", CARD_Y + 72, 20,
                      TEXT_MAIN, width);
        text_centered("Ski the gates, JUMP the pines!", CARD_Y + 94, 20, TEXT_MAIN, width);
        if (!w->pad_enabled) {           /* With PAD on, the joystick lines take these two rows. */
            text_centered("Off a ramp, tap JUMP to spin!", CARD_Y + 116, 20, TEXT_MAIN, width);
            text_centered("Avalanche? Jump pines to flee!", CARD_Y + 138, 20, TEXT_ACCENT, width);
        }
    }
    if (w->best > 0) {
        text_centered(TextFormat("BEST %lu", (unsigned long)w->best), CARD_Y + 274, 18, TEXT_ACCENT, width);
    }
    draw_toggle(APP_GAME_TILT_BUTTON_X, APP_GAME_TILT_BUTTON_W, w->tilt_enabled ? "TILT: ON" : "TILT: OFF",
                w->tilt_enabled);
    draw_toggle(APP_GAME_PAD_BUTTON_X, APP_GAME_TILT_BUTTON_W, w->pad_enabled ? "PAD: ON" : "PAD: OFF",
                w->pad_enabled);
    draw_toggle(APP_GAME_CH_BUTTON_X, APP_GAME_CH_BUTTON_W, channel_label(w), false);
    const bool pads = w->pad_enabled && any_slot_connected(w);
    if (w->pad_enabled) {
        draw_slot_line(w, 0, width / 2 - 95, CARD_Y + 120);
        draw_slot_line(w, 1, width / 2 + 95, CARD_Y + 120);
        text_centered(claim_text(w, over ? "ski again" : "ski"), CARD_Y + 143, PAD_TEXT, TEXT_ACCENT, width);
        /* The channel in use, under the buttons that set it. */
        const char *link = any_slot_taken(w) ? TextFormat("PAD CH %u | Hold SELECT 1 s to leave", (unsigned)w->channel) :
                           TextFormat("PAD CH %u", (unsigned)w->channel);
        text_centered(link, CARD_Y + 208, PAD_TEXT, Fade(TEXT_MAIN, 0.7f), width);
    }
    if ((w->tick / 15U) % 2U == 0U) {
        const char *start = pads ? (over ? "TAP OR A TO SKI AGAIN" : "TAP OR A TO SKI") :
                            (over ? "TAP TO SKI AGAIN" : "TAP TO SKI");
        text_centered(start, CARD_Y + 238, 24, TEXT_MAIN, width);
    }
}

void game_view_draw(const app_game_world_t *w, int width, int height)
{
    if (!w) {
        return;
    }
    draw_slope(w, width, height);
    if (w->phase != APP_GAME_PHASE_MENU) {
        draw_actors(w);
        draw_shower(w);
        draw_boost(w);
        draw_avalanche(w, width);
        if (w->phase == APP_GAME_PHASE_PLAY && w->rescue != APP_GAME_RESCUE_NONE) {
            draw_skier(w);
        }
        draw_popup(w, width);
        draw_headline(w, width);
    } else {
        /* Title scenery above and below the card. */
        draw_tree(70.0f, 70.0f);
        draw_tree(110.0f, 82.0f);
        draw_tree(404.0f, 74.0f);
        draw_flag(196.0f, 76.0f, FLAG_RED, true);
        draw_flag(196.0f + (float)APP_GAME_GATE_WIDTH, 76.0f, FLAG_BLUE, false);
        draw_tree(96.0f, 468.0f);
        draw_ramp(240.0f, 462.0f);
        draw_tree(380.0f, 470.0f);
    }
    if (w->phase == APP_GAME_PHASE_MENU || w->phase == APP_GAME_PHASE_OVER) {
        draw_title_card(w, width, height);
        return;
    }
    draw_hud(w, width);
    draw_avalanche_banner(w, width);
    if (w->phase == APP_GAME_PHASE_PLAY && !w->paused) {
        draw_jump_button(w);
    }
    if (w->paused) {
        draw_pause_menu(w, width, height);
    }
}
