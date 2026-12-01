#include "ringbuf.h"

void ringbuf_init(ringbuf_t *rb, uint8_t *storage, uint16_t size)
{
    rb->buf = storage;
    rb->size = size;
    rb->head = 0U;
    rb->tail = 0U;
}

uint16_t ringbuf_used(const ringbuf_t *rb)
{
    return (uint16_t)(rb->head - rb->tail);
}

uint16_t ringbuf_free(const ringbuf_t *rb)
{
    return (uint16_t)(rb->size - ringbuf_used(rb));
}

void ringbuf_reset(ringbuf_t *rb)
{
    rb->tail = rb->head;
}

uint16_t ringbuf_write(ringbuf_t *rb, const uint8_t *data, uint16_t len)
{
    uint16_t space = ringbuf_free(rb);
    uint16_t i;

    if (len > space) {
        len = space;
    }
    for (i = 0U; i < len; i++) {
        rb->buf[rb->head % rb->size] = data[i];
        rb->head = (uint16_t)(rb->head + 1U);
    }
    return len;
}

uint16_t ringbuf_read(ringbuf_t *rb, uint8_t *data, uint16_t len)
{
    uint16_t used = ringbuf_used(rb);
    uint16_t i;

    if (len > used) {
        len = used;
    }
    for (i = 0U; i < len; i++) {
        data[i] = rb->buf[rb->tail % rb->size];
        rb->tail = (uint16_t)(rb->tail + 1U);
    }
    return len;
}

int ringbuf_peek(const ringbuf_t *rb)
{
    if (rb->head == rb->tail) {
        return -1;
    }
    return (int)rb->buf[rb->tail % rb->size];
}

int ringbuf_get(ringbuf_t *rb)
{
    int c = ringbuf_peek(rb);

    if (c >= 0) {
        rb->tail = (uint16_t)(rb->tail + 1U);
    }
    return c;
}
