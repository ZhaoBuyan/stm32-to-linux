/**
 * @file    event_queue.h
 * @brief   Fixed-size event queue between ISRs and the background loop.
 */
#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EVENT_QUEUE_DEPTH 32U

typedef enum {
    EVT_NONE = 0,
    EVT_EC11_CW,
    EVT_EC11_CCW,
    EVT_BTN_SHORT,
    EVT_BTN_LONG,
    EVT_GPS_FRAME,     /**< a valid RMC was decoded, value unused */
    EVT_CRASH_CANDIDATE,
    EVT_PC_FRAME,      /**< a PC frame was validated */
    EVT_SENSOR_ERROR,
    EVT_PERIODIC
} event_type_t;

typedef struct {
    uint16_t type;
    int16_t  value;
    uint32_t tick_ms;
} event_t;

typedef struct {
    event_t  items[EVENT_QUEUE_DEPTH];
    uint8_t  head;
    uint8_t  tail;
    uint8_t  count;
    uint32_t dropped;
    void (*lock)(void);
    void (*unlock)(void);
} event_queue_t;

void event_queue_init(event_queue_t *q, void (*lock)(void), void (*unlock)(void));
bool event_queue_push(event_queue_t *q, uint16_t type, int16_t value, uint32_t now_ms);
bool event_queue_push_isr(event_queue_t *q, uint16_t type, int16_t value, uint32_t now_ms);
bool event_queue_pop(event_queue_t *q, event_t *out);
uint8_t event_queue_count(const event_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* EVENT_QUEUE_H */
