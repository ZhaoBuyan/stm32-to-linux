/**
 * @file    ringbuf.h
 * @brief   Single producer / single consumer byte FIFO.
 *
 * The producer is normally an ISR (UART DMA idle callback) and the consumer is
 * the background main loop. head/tail are free-running indices; fill level is
 * (head - tail) and is never allowed to exceed size.
 */
#ifndef RINGBUF_H
#define RINGBUF_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *buf;
    uint16_t size;
    volatile uint16_t head;
    volatile uint16_t tail;
} ringbuf_t;

void     ringbuf_init(ringbuf_t *rb, uint8_t *storage, uint16_t size);
uint16_t ringbuf_free(const ringbuf_t *rb);
uint16_t ringbuf_used(const ringbuf_t *rb);
void     ringbuf_reset(ringbuf_t *rb);

/** @return bytes actually written (may be less than len when full). */
uint16_t ringbuf_write(ringbuf_t *rb, const uint8_t *data, uint16_t len);

/** @return bytes actually read (may be less than len when empty). */
uint16_t ringbuf_read(ringbuf_t *rb, uint8_t *data, uint16_t len);

/** @return -1 when empty. */
int ringbuf_peek(const ringbuf_t *rb);

/** @return -1 when empty. */
int ringbuf_get(ringbuf_t *rb);

#ifdef __cplusplus
}
#endif

#endif /* RINGBUF_H */
