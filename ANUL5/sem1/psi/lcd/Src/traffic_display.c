/*
 * Traffic light on the ILI9341 (320x240 landscape):
 *  - left: housing with 3 lamps (lit lamp = bright, off lamp = dim)
 *  - right: big 7-segment countdown (seconds left in the current phase)
 * Non-blocking state machine driven by HAL_GetTick().
 */
#include "traffic_display.h"
#include "ili9341.h"

/* ---- Timing (ms) ---- */
#define T_RED          5000U
#define T_RED_YELLOW   1000U
#define T_GREEN        5000U
#define T_GREEN_BLINK  2000U
#define T_YELLOW       2000U
#define T_BLINK_HALF    250U

/* ---- Layout ---- */
#define HOUSE_X   30
#define HOUSE_Y   15
#define HOUSE_W   90
#define HOUSE_H  210
#define LAMP_X    75
#define LAMP_R    25
#define RED_Y     65
#define YEL_Y    120
#define GRN_Y    175

#define DIGIT_X  190
#define DIGIT_Y   60
#define DIGIT_W   70
#define DIGIT_H  120
#define DIGIT_T   14

/* Dim (off) lamp colors, RGB565 */
#define DIM_RED     0x4000
#define DIM_YELLOW  0x4200
#define DIM_GREEN   0x0200

typedef enum {
    ST_RED,
    ST_RED_YELLOW,
    ST_GREEN,
    ST_GREEN_BLINK,
    ST_YELLOW
} State_t;

static State_t  state;
static uint32_t stateStart;
static uint32_t lastToggle;
static uint8_t  blinkLevel;

/* ---- 7-segment digit ---- bit0=a, bit1=b, ... bit6=g */
static const uint8_t SEG[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static void draw_digit(uint8_t d, uint16_t color)
{
    static int8_t   shown = -1;
    static uint16_t shownColor = 0;

    if (d > 9) d = 10;                         /* 10 = blank (hide the digit) */
    if (shown == (int8_t)d && shownColor == color) return;
    shown = (int8_t)d;
    shownColor = color;

    const int16_t x = DIGIT_X, y = DIGIT_Y, w = DIGIT_W, t = DIGIT_T;
    const int16_t L = (DIGIT_H - 3 * t) / 2;   /* vertical segment length */

    ILI9341_FillRect(x, y, w, DIGIT_H, COLOR_BLACK);
    if (d == 10) return;

    uint8_t m = SEG[d];
    if (m & 0x01) ILI9341_FillRect(x + t,     y,                 w - 2 * t, t, color); /* a */
    if (m & 0x02) ILI9341_FillRect(x + w - t, y + t,             t, L,        color); /* b */
    if (m & 0x04) ILI9341_FillRect(x + w - t, y + 2 * t + L,     t, L,        color); /* c */
    if (m & 0x08) ILI9341_FillRect(x + t,     y + 2 * t + 2 * L, w - 2 * t, t, color); /* d */
    if (m & 0x10) ILI9341_FillRect(x,         y + 2 * t + L,     t, L,        color); /* e */
    if (m & 0x20) ILI9341_FillRect(x,         y + t,             t, L,        color); /* f */
    if (m & 0x40) ILI9341_FillRect(x + t,     y + t + L,         w - 2 * t, t, color); /* g */
}

/* ---- Lamps: only redraw a lamp when its state changes ---- */
static void draw_lamps(uint8_t r, uint8_t y, uint8_t g)
{
    static int8_t pr = -1, py = -1, pg = -1;

    if (r != pr) { ILI9341_FillCircle(LAMP_X, RED_Y, LAMP_R, r ? COLOR_RED    : DIM_RED);    pr = r; }
    if (y != py) { ILI9341_FillCircle(LAMP_X, YEL_Y, LAMP_R, y ? COLOR_YELLOW : DIM_YELLOW); py = y; }
    if (g != pg) { ILI9341_FillCircle(LAMP_X, GRN_Y, LAMP_R, g ? COLOR_GREEN  : DIM_GREEN);  pg = g; }
}

static uint32_t phase_ms(State_t s)
{
    switch (s) {
    case ST_RED:         return T_RED;
    case ST_RED_YELLOW:  return T_RED_YELLOW;
    case ST_GREEN:       return T_GREEN;
    case ST_GREEN_BLINK: return T_GREEN_BLINK;
    default:             return T_YELLOW;
    }
}

static uint16_t phase_color(State_t s)
{
    switch (s) {
    case ST_RED:         return COLOR_RED;
    case ST_GREEN:
    case ST_GREEN_BLINK: return COLOR_GREEN;
    default:             return COLOR_YELLOW;   /* RED_YELLOW, YELLOW */
    }
}

static void enter_state(State_t s, uint32_t now)
{
    state = s;
    stateStart = now;
    lastToggle = now;
    blinkLevel = 0;

    switch (s) {
    case ST_RED:         draw_lamps(1, 0, 0); break;
    case ST_RED_YELLOW:  draw_lamps(1, 1, 0); break;
    case ST_GREEN:       draw_lamps(0, 0, 1); break;
    case ST_GREEN_BLINK: draw_lamps(0, 0, 0); break;
    case ST_YELLOW:      draw_lamps(0, 1, 0); break;
    }
}

void Traffic_Init(void)
{
    ILI9341_FillScreen(COLOR_BLACK);
    ILI9341_FillRect(HOUSE_X, HOUSE_Y, HOUSE_W, HOUSE_H, COLOR_DGRAY);
    enter_state(ST_RED, HAL_GetTick());
}

void Traffic_Update(void)
{
    uint32_t now     = HAL_GetTick();
    uint32_t elapsed = now - stateStart;

    switch (state)
    {
    case ST_RED:
        if (elapsed >= T_RED)        enter_state(ST_RED_YELLOW, now);
        break;
    case ST_RED_YELLOW:
        if (elapsed >= T_RED_YELLOW) enter_state(ST_GREEN, now);
        break;
    case ST_GREEN:
        if (elapsed >= T_GREEN)      enter_state(ST_GREEN_BLINK, now);
        break;
    case ST_GREEN_BLINK:
        if ((now - lastToggle) >= T_BLINK_HALF) {
            lastToggle = now;
            blinkLevel ^= 1U;
            draw_lamps(0, 0, blinkLevel);
        }
        if (elapsed >= T_GREEN_BLINK) enter_state(ST_YELLOW, now);
        break;
    case ST_YELLOW:
        if (elapsed >= T_YELLOW)     enter_state(ST_RED, now);
        break;
    }

    /* Countdown: whole seconds left in the current phase (rounded up) */
    elapsed = now - stateStart;
    uint32_t total = phase_ms(state);
    uint32_t left  = (elapsed >= total) ? 0U : (total - elapsed);
    if (state == ST_RED_YELLOW || state == ST_YELLOW) {
        draw_digit(10, COLOR_BLACK);           /* no number during yellow */
    } else {
        draw_digit((uint8_t)((left + 999U) / 1000U), phase_color(state));
    }
}
