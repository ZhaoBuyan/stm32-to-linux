/**
 * @file    ec11.h
 * @brief   EC11 rotary encoder + push button, polled every 5 ms.
 *
 * Polling (instead of four EXTI lines) keeps the ISR set small and makes the
 * debounce deterministic; 5 ms is far below the fastest human detent rate.
 */
#ifndef EC11_H
#define EC11_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EC11_EV_NONE = 0,
    EC11_EV_CW,
    EC11_EV_CCW,
    EC11_EV_PRESS,
    EC11_EV_LONG
} ec11_event_t;

typedef struct {
    const platform_t *plat;
    uint8_t  last_ab;
    uint32_t last_edge_ms;
    int8_t   detent_accum;
    uint8_t  sw_stable;
    uint32_t sw_change_ms;
    uint32_t press_start_ms;
    bool     pressed;
    bool     long_fired;
    uint32_t rotations;
    uint32_t presses;
    uint32_t bounce_events;
} ec11_t;

void ec11_init(ec11_t *e, const platform_t *plat);

/** @return at most one event per call; call every 5 ms. */
ec11_event_t ec11_poll(ec11_t *e, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* EC11_H */
