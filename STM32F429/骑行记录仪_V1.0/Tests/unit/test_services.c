#include "test_util.h"

#include "event_queue.h"
#include "ringbuf.h"
#include "scheduler.h"

static int s_ticks;
static uint32_t s_last_period;

static void task_a(uint32_t now, void *ctx)
{
    (void)now;
    (void)ctx;
    s_ticks++;
}

static void task_b(uint32_t now, void *ctx)
{
    (void)now;
    s_last_period = *(uint32_t *)ctx;
}

void test_services(void)
{
    uint8_t storage[7];
    ringbuf_t rb;
    uint8_t out[16];
    uint8_t in[10] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U};
    event_queue_t q;
    event_t ev;
    scheduler_t sch;
    uint32_t period = 100U;
    int i;

    /* ---- ring buffer ---- */
    ringbuf_init(&rb, storage, sizeof(storage));
    CHECK_EQ_I(ringbuf_free(&rb), 7);
    CHECK_EQ_I(ringbuf_write(&rb, in, 5U), 5);
    CHECK_EQ_I(ringbuf_used(&rb), 5);
    CHECK_EQ_I(ringbuf_write(&rb, in, 10U), 2); /* only 2 slots left */
    CHECK_EQ_I(ringbuf_used(&rb), 7);
    CHECK_EQ_I(ringbuf_read(&rb, out, 3U), 3);
    CHECK_EQ_I(out[0], 0);
    CHECK_EQ_I(out[2], 2);
    /* wrap around: only 3 free slots remain */
    CHECK_EQ_I(ringbuf_write(&rb, in, 4U), 3);
    CHECK_EQ_I(ringbuf_used(&rb), 7);
    CHECK_EQ_I(ringbuf_read(&rb, out, 8U), 7);
    CHECK_EQ_I(out[0], 3);
    CHECK_EQ_I(out[6], 2);
    CHECK_EQ_I(ringbuf_peek(&rb), -1);

    /* ---- event queue ---- */
    event_queue_init(&q, NULL, NULL);
    for (i = 0; i < 40; i++) {
        (void)event_queue_push(&q, EVT_BTN_SHORT, (int16_t)i, 100U);
    }
    CHECK_EQ_I(event_queue_count(&q), EVENT_QUEUE_DEPTH);
    CHECK_EQ_I(q.dropped, 40U - EVENT_QUEUE_DEPTH);
    CHECK(event_queue_pop(&q, &ev));
    CHECK_EQ_I(ev.type, EVT_BTN_SHORT);
    CHECK_EQ_I(ev.value, 0);
    CHECK_EQ_I(event_queue_count(&q), EVENT_QUEUE_DEPTH - 1U);

    /* ---- scheduler ---- */
    scheduler_init(&sch);
    s_ticks = 0;
    CHECK(scheduler_add(&sch, 10U, task_a, NULL) >= 0);
    CHECK(scheduler_add(&sch, 100U, task_b, &period) >= 0);
    scheduler_run(&sch, 0U);
    CHECK_EQ_I(s_ticks, 0); /* tasks start one period after the first call */
    scheduler_run(&sch, 5U);
    CHECK_EQ_I(s_ticks, 0);
    scheduler_run(&sch, 10U);
    CHECK_EQ_I(s_ticks, 1);
    scheduler_run(&sch, 20U);
    CHECK_EQ_I(s_ticks, 2);
    scheduler_run(&sch, 100U);
    CHECK_EQ_I(s_ticks, 3);
    CHECK_EQ_I(s_last_period, 100);
    scheduler_set_enabled(&sch, 0, false);
    scheduler_run(&sch, 200U);
    CHECK_EQ_I(s_ticks, 3);
    /* tick wrap must not stall the scheduler */
    sch.tasks[1].last_ms = 0xFFFFFF80UL;
    s_last_period = 0U;
    scheduler_run(&sch, 0x00000010UL);
    CHECK_EQ_I(s_last_period, 100);
}
