/**
 * @file    scheduler.h
 * @brief   Cooperative, deadline based task scheduler (no RTOS).
 *
 * Tasks never sleep: scheduler_run() calls the functions whose period elapsed.
 * Time comparisons use unsigned subtraction so a 32-bit tick wrap is harmless.
 */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCHED_MAX_TASKS 12U

typedef void (*sched_task_fn)(uint32_t now_ms, void *ctx);

typedef struct {
    sched_task_fn fn;
    void         *ctx;
    uint32_t      period_ms;
    uint32_t      last_ms;
    bool          enabled;
} sched_task_t;

typedef struct {
    sched_task_t tasks[SCHED_MAX_TASKS];
    uint8_t      count;
} scheduler_t;

void scheduler_init(scheduler_t *s);

/** @return task index, or -1 when the table is full. */
int scheduler_add(scheduler_t *s, uint32_t period_ms, sched_task_fn fn, void *ctx);

void scheduler_set_enabled(scheduler_t *s, int index, bool enabled);

/** Run every due task once. Must not block. */
void scheduler_run(scheduler_t *s, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* SCHEDULER_H */
