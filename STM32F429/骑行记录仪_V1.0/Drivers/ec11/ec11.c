#include "ec11.h"

#define DEBOUNCE_EDGE_MS 3U
#define DETENT_STEPS 4
#define SW_DEBOUNCE_MS 20U
#define LONG_PRESS_MS 1200U

/* Quadrature transition table, indexed by (previous << 2) | current.
 * Each valid step is +1 (clockwise) or -1 (counter clockwise), illegal
 * transitions (both phases at once) are ignored. */
static const int8_t k_quad[16] = {
    0, -1, 1, 0,
    1, 0, 0, -1,
    -1, 0, 0, 1,
    0, 1, -1, 0
};

static uint8_t read_ab(const ec11_t *e)
{
    uint8_t a = e->plat->gpio_read(PIN_EC11_A) ? 1U : 0U;
    uint8_t b = e->plat->gpio_read(PIN_EC11_B) ? 1U : 0U;

    return (uint8_t)((a << 1) | b);
}

void ec11_init(ec11_t *e, const platform_t *plat)
{
    e->plat = plat;
    e->last_ab = read_ab(e);
    e->last_edge_ms = 0U;
    e->detent_accum = 0;
    e->sw_stable = 1U;
    e->sw_change_ms = 0U;
    e->press_start_ms = 0U;
    e->pressed = false;
    e->long_fired = false;
    e->rotations = 0U;
    e->presses = 0U;
    e->bounce_events = 0U;
}

static ec11_event_t poll_rotation(ec11_t *e, uint32_t now_ms)
{
    uint8_t ab = read_ab(e);
    int8_t step;

    if (ab == e->last_ab) {
        return EC11_EV_NONE;
    }
    if ((uint32_t)(now_ms - e->last_edge_ms) < DEBOUNCE_EDGE_MS) {
        e->bounce_events++;
        return EC11_EV_NONE;
    }
    step = k_quad[(e->last_ab << 2) | ab];
    e->last_ab = ab;
    e->last_edge_ms = now_ms;
    if (step == 0) {
        return EC11_EV_NONE;
    }
    e->detent_accum = (int8_t)(e->detent_accum + step);
    if (e->detent_accum >= DETENT_STEPS) {
        e->detent_accum = 0;
        e->rotations++;
        return EC11_EV_CW;
    }
    if (e->detent_accum <= -DETENT_STEPS) {
        e->detent_accum = 0;
        e->rotations++;
        return EC11_EV_CCW;
    }
    return EC11_EV_NONE;
}

static ec11_event_t poll_button(ec11_t *e, uint32_t now_ms)
{
    uint8_t level = e->plat->gpio_read(PIN_EC11_SW) ? 1U : 0U;

    if (level != e->sw_stable) {
        if ((uint32_t)(now_ms - e->sw_change_ms) >= SW_DEBOUNCE_MS) {
            e->sw_stable = level;
            e->sw_change_ms = now_ms;
            if (level == 0U) {
                e->pressed = true;
                e->press_start_ms = now_ms;
                e->long_fired = false;
            } else {
                e->pressed = false;
                if ((uint32_t)(now_ms - e->press_start_ms) >= 20U) {
                    e->presses++;
                    return EC11_EV_PRESS;
                }
                return EC11_EV_NONE;
            }
        }
        return EC11_EV_NONE;
    }
    e->sw_change_ms = now_ms;

    if (e->pressed && !e->long_fired &&
        ((uint32_t)(now_ms - e->press_start_ms) >= LONG_PRESS_MS)) {
        e->long_fired = true;
        return EC11_EV_LONG;
    }
    return EC11_EV_NONE;
}

ec11_event_t ec11_poll(ec11_t *e, uint32_t now_ms)
{
    ec11_event_t ev = poll_rotation(e, now_ms);

    if (ev != EC11_EV_NONE) {
        return ev;
    }
    return poll_button(e, now_ms);
}
