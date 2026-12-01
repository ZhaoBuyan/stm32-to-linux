#include "scheduler.h"

#include <string.h>

void scheduler_init(scheduler_t *s)
{
    memset(s, 0, sizeof(*s));
}

int scheduler_add(scheduler_t *s, uint32_t period_ms, sched_task_fn fn, void *ctx)
{
    int idx;

    if ((s->count >= SCHED_MAX_TASKS) || (period_ms == 0U) || (fn == NULL)) {
        return -1;
    }
    idx = (int)s->count;
    s->tasks[idx].fn = fn;
    s->tasks[idx].ctx = ctx;
    s->tasks[idx].period_ms = period_ms;
    s->tasks[idx].last_ms = 0U;
    s->tasks[idx].enabled = true;
    s->count++;
    return idx;
}

void scheduler_set_enabled(scheduler_t *s, int index, bool enabled)
{
    if ((index >= 0) && (index < (int)s->count)) {
        s->tasks[index].enabled = enabled;
    }
}

void scheduler_run(scheduler_t *s, uint32_t now_ms)
{
    uint8_t i;

    for (i = 0U; i < s->count; i++) {
        sched_task_t *t = &s->tasks[i];

        if (!t->enabled) {
            continue;
        }
        if ((uint32_t)(now_ms - t->last_ms) >= t->period_ms) {
            /* Advance by one period only: a late task must not storm. */
            t->last_ms = now_ms;
            t->fn(now_ms, t->ctx);
        }
    }
}
