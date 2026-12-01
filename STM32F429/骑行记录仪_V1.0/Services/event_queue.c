#include "event_queue.h"

#include <string.h>

static void noop_lock(void)
{
}

void event_queue_init(event_queue_t *q, void (*lock)(void), void (*unlock)(void))
{
    memset(q, 0, sizeof(*q));
    q->lock = (lock != NULL) ? lock : noop_lock;
    q->unlock = (unlock != NULL) ? unlock : noop_lock;
}

bool event_queue_push(event_queue_t *q, uint16_t type, int16_t value, uint32_t now_ms)
{
    bool ok = false;

    q->lock();
    if (q->count < EVENT_QUEUE_DEPTH) {
        q->items[q->head].type = type;
        q->items[q->head].value = value;
        q->items[q->head].tick_ms = now_ms;
        q->head = (uint8_t)((q->head + 1U) % EVENT_QUEUE_DEPTH);
        q->count++;
        ok = true;
    } else {
        q->dropped++; /* newest event wins? no: keep the oldest, count the loss */
    }
    q->unlock();
    return ok;
}

bool event_queue_push_isr(event_queue_t *q, uint16_t type, int16_t value, uint32_t now_ms)
{
    return event_queue_push(q, type, value, now_ms);
}

bool event_queue_pop(event_queue_t *q, event_t *out)
{
    bool ok = false;

    q->lock();
    if (q->count > 0U) {
        *out = q->items[q->tail];
        q->tail = (uint8_t)((q->tail + 1U) % EVENT_QUEUE_DEPTH);
        q->count--;
        ok = true;
    }
    q->unlock();
    return ok;
}

uint8_t event_queue_count(const event_queue_t *q)
{
    return q->count;
}
