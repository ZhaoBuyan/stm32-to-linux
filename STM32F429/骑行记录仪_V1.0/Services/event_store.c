#include "event_store.h"

#include <string.h>

#include "bytes.h"
#include "util_crc.h"

#define EV_MAGIC0 'E'
#define EV_MAGIC1 'V'
#define EV_MAGIC2 'T'
#define EV_MAGIC3 '1'

static void ev_encode(uint8_t *buf, const event_record_t *ev)
{
    memset(buf, 0, EVENT_RECORD_SIZE);
    buf[0] = EV_MAGIC0;
    buf[1] = EV_MAGIC1;
    buf[2] = EV_MAGIC2;
    buf[3] = EV_MAGIC3;
    buf[4] = ev->type;
    buf[5] = ev->severity;
    wr_u16(&buf[6], ev->value);
    wr_u32(&buf[8], ev->utc);
    wr_u16(&buf[14], crc16_ccitt_false(buf, 14U));
}

static bool ev_decode(const uint8_t *buf, event_record_t *ev)
{
    if ((buf[0] != EV_MAGIC0) || (buf[1] != EV_MAGIC1) ||
        (buf[2] != EV_MAGIC2) || (buf[3] != EV_MAGIC3)) {
        return false;
    }
    if (rd_u16(&buf[14]) != crc16_ccitt_false(buf, 14U)) {
        return false;
    }
    ev->type = buf[4];
    ev->severity = buf[5];
    ev->value = rd_u16(&buf[6]);
    ev->utc = rd_u32(&buf[8]);
    return true;
}

uint8_t event_store_count(flash_if_t *flash)
{
    uint8_t i;
    uint8_t count = 0U;

    for (i = 0U; i < EVENT_CAPACITY; i++) {
        uint8_t buf[EVENT_RECORD_SIZE];
        event_record_t ev;

        if (!flash_read(flash, EVENT_BASE_ADDR + (uint32_t)i * EVENT_RECORD_SIZE, buf,
                        EVENT_RECORD_SIZE)) {
            break;
        }
        if (buf[0] == 0xFFU) {
            break;
        }
        if (!ev_decode(buf, &ev)) {
            break;
        }
        count++;
    }
    return count;
}

bool event_store_append(flash_if_t *flash, uint8_t type, uint8_t severity,
                        uint16_t value, uint32_t utc)
{
    uint8_t count = event_store_count(flash);
    event_record_t ev;
    uint8_t buf[EVENT_RECORD_SIZE];

    if (count >= EVENT_CAPACITY) {
        if (!flash_erase_sector(flash, EVENT_BASE_ADDR)) {
            return false;
        }
        count = 0U;
    }
    ev.type = type;
    ev.severity = severity;
    ev.value = value;
    ev.utc = utc;
    ev_encode(buf, &ev);
    return flash_program(flash, EVENT_BASE_ADDR + (uint32_t)count * EVENT_RECORD_SIZE, buf,
                         EVENT_RECORD_SIZE);
}

uint8_t event_store_list(flash_if_t *flash, event_record_t *out, uint8_t max)
{
    uint8_t count = event_store_count(flash);
    uint8_t n = (count < max) ? count : max;
    uint8_t i;

    for (i = 0U; i < n; i++) {
        uint8_t index = (uint8_t)(count - 1U - i);
        uint8_t buf[EVENT_RECORD_SIZE];

        if (!flash_read(flash, EVENT_BASE_ADDR + (uint32_t)index * EVENT_RECORD_SIZE, buf,
                        EVENT_RECORD_SIZE)) {
            return i;
        }
        if (!ev_decode(buf, &out[i])) {
            return i;
        }
    }
    return n;
}
