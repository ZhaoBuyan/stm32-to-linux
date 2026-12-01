#include "trip_store.h"

#include <string.h>

#include "bytes.h"
#include "util_crc.h"

#define HDR_MAGIC0 'B'
#define HDR_MAGIC1 'K'
#define HDR_MAGIC2 'T'
#define HDR_MAGIC3 'H'
#define SUM_MAGIC0 'B'
#define SUM_MAGIC1 'K'
#define SUM_MAGIC2 'S'
#define SUM_MAGIC3 'M'

#define HDR_OFFSET 0x000U
#define SUM_OFFSET 0x040U
#define POINTS_OFFSET 0x1000U

#define REC_VERSION 1U
#define HDR_SIZE 32U
#define SUM_SIZE 32U
#define POINT_SIZE 32U

/* One sector staging buffer for recovery scans (4 KiB, .bss). */
static uint8_t s_sector[FLASH_SECTOR_SIZE];

static uint32_t slot_base(uint8_t slot)
{
    return TRIP_BASE_ADDR + (uint32_t)slot * TRIP_SLOT_SIZE;
}

static uint32_t point_addr(uint8_t slot, uint16_t index)
{
    uint16_t sector = (uint16_t)(index / TRIP_POINTS_PER_SECTOR);
    uint16_t offset = (uint16_t)(index % TRIP_POINTS_PER_SECTOR);

    return slot_base(slot) + POINTS_OFFSET + (uint32_t)sector * FLASH_SECTOR_SIZE +
           (uint32_t)offset * POINT_SIZE;
}

static void header_encode(uint8_t *buf, uint32_t trip_id, uint32_t start_utc,
                          uint32_t start_ms, uint16_t capacity)
{
    memset(buf, 0, HDR_SIZE);
    buf[0] = HDR_MAGIC0;
    buf[1] = HDR_MAGIC1;
    buf[2] = HDR_MAGIC2;
    buf[3] = HDR_MAGIC3;
    wr_u16(&buf[4], REC_VERSION);
    wr_u16(&buf[6], HDR_SIZE);
    wr_u32(&buf[8], trip_id);
    wr_u32(&buf[12], start_utc);
    wr_u32(&buf[16], start_ms);
    wr_u16(&buf[20], capacity);
    wr_u16(&buf[22], 0U);
    wr_u16(&buf[24], crc16_ccitt_false(buf, 24U));
}

static bool header_decode(const uint8_t *buf, uint32_t *trip_id, uint32_t *start_utc)
{
    if ((buf[0] != HDR_MAGIC0) || (buf[1] != HDR_MAGIC1) ||
        (buf[2] != HDR_MAGIC2) || (buf[3] != HDR_MAGIC3)) {
        return false;
    }
    if ((rd_u16(&buf[4]) != REC_VERSION) || (rd_u16(&buf[6]) != HDR_SIZE)) {
        return false;
    }
    if (rd_u16(&buf[24]) != crc16_ccitt_false(buf, 24U)) {
        return false;
    }
    *trip_id = rd_u32(&buf[8]);
    *start_utc = rd_u32(&buf[12]);
    return true;
}

static void summary_encode(uint8_t *buf, uint32_t trip_id, uint32_t end_utc,
                           uint32_t distance_m, uint32_t moving_s, uint16_t points,
                           uint16_t max_speed, uint8_t crash_count)
{
    memset(buf, 0, SUM_SIZE);
    buf[0] = SUM_MAGIC0;
    buf[1] = SUM_MAGIC1;
    buf[2] = SUM_MAGIC2;
    buf[3] = SUM_MAGIC3;
    wr_u16(&buf[4], REC_VERSION);
    wr_u16(&buf[6], SUM_SIZE);
    wr_u32(&buf[8], trip_id);
    wr_u32(&buf[12], end_utc);
    wr_u32(&buf[16], distance_m);
    wr_u32(&buf[20], moving_s);
    wr_u16(&buf[24], points);
    wr_u16(&buf[26], max_speed);
    buf[28] = crash_count;
    buf[29] = 0U;
    wr_u16(&buf[30], crc16_ccitt_false(buf, 30U));
}

static bool summary_decode(const uint8_t *buf, trip_info_t *info)
{
    if ((buf[0] != SUM_MAGIC0) || (buf[1] != SUM_MAGIC1) ||
        (buf[2] != SUM_MAGIC2) || (buf[3] != SUM_MAGIC3)) {
        return false;
    }
    if ((rd_u16(&buf[4]) != REC_VERSION) || (rd_u16(&buf[6]) != SUM_SIZE)) {
        return false;
    }
    if (rd_u16(&buf[30]) != crc16_ccitt_false(buf, 30U)) {
        return false;
    }
    info->trip_id = rd_u32(&buf[8]);
    info->distance_m = rd_u32(&buf[16]);
    info->moving_s = rd_u32(&buf[20]);
    info->points = rd_u16(&buf[24]);
    info->max_speed_kmh_x100 = rd_u16(&buf[26]);
    info->crash_count = buf[28];
    info->flags |= TRIP_INFO_FLAG_SUMMARY;
    return true;
}

static void point_encode(uint8_t *buf, const trip_point_t *pt)
{
    memset(buf, 0, POINT_SIZE);
    wr_u32(&buf[0], pt->t_offset_s);
    wr_i32(&buf[4], pt->lat_e7);
    wr_i32(&buf[8], pt->lon_e7);
    wr_u16(&buf[12], pt->speed_kmh_x100);
    buf[14] = pt->tag;
    buf[15] = pt->flags;
    wr_u16(&buf[16], crc16_ccitt_false(buf, 16U));
}

static bool point_decode(const uint8_t *buf, trip_point_t *pt)
{
    if (rd_u16(&buf[16]) != crc16_ccitt_false(buf, 16U)) {
        return false;
    }
    pt->t_offset_s = rd_u32(&buf[0]);
    pt->lat_e7 = rd_i32(&buf[4]);
    pt->lon_e7 = rd_i32(&buf[8]);
    pt->speed_kmh_x100 = rd_u16(&buf[12]);
    pt->tag = buf[14];
    pt->flags = buf[15];
    return (pt->flags & 0x01U) != 0U;
}

void trip_store_init(trip_store_t *ts, flash_if_t *flash)
{
    memset(ts, 0, sizeof(*ts));
    ts->flash = flash;
    ts->slot = -1;
    ts->active = false;
}

uint16_t trip_store_capacity(void)
{
    return (uint16_t)TRIP_POINT_CAPACITY;
}

uint8_t trip_store_scan(trip_store_t *ts)
{
    uint8_t slot;
    uint8_t count = 0U;

    for (slot = 0U; slot < TRIP_SLOT_COUNT; slot++) {
        uint8_t buf[HDR_SIZE];
        uint32_t id;
        uint32_t start;

        if (!flash_read(ts->flash, slot_base(slot) + HDR_OFFSET, buf, HDR_SIZE)) {
            continue;
        }
        if (header_decode(buf, &id, &start)) {
            count++;
        }
    }
    return count;
}

int trip_store_begin(trip_store_t *ts, uint32_t trip_id, uint32_t start_utc, uint32_t start_ms)
{
    uint8_t slot;
    int chosen = -1;
    uint32_t oldest_utc = 0xFFFFFFFFUL;
    int oldest_slot = -1;

    for (slot = 0U; slot < TRIP_SLOT_COUNT; slot++) {
        uint8_t buf[HDR_SIZE];
        uint32_t id;
        uint32_t start;

        if (!flash_read(ts->flash, slot_base(slot) + HDR_OFFSET, buf, HDR_SIZE)) {
            return -1;
        }
        if (!header_decode(buf, &id, &start)) {
            if (chosen < 0) {
                chosen = (int)slot;
            }
        } else if (start < oldest_utc) {
            oldest_utc = start;
            oldest_slot = (int)slot;
        }
    }
    if (chosen < 0) {
        chosen = oldest_slot;
    }
    if (chosen < 0) {
        return -1;
    }

    if (!flash_erase_sector(ts->flash, slot_base((uint8_t)chosen))) {
        return -1;
    }
    {
        uint8_t buf[HDR_SIZE];

        header_encode(buf, trip_id, start_utc, start_ms, (uint16_t)TRIP_POINT_CAPACITY);
        if (!flash_program(ts->flash, slot_base((uint8_t)chosen) + HDR_OFFSET, buf, HDR_SIZE)) {
            return -1;
        }
    }
    ts->slot = (int8_t)chosen;
    ts->written = 0U;
    ts->next_sector = 1U;
    ts->trip_id = trip_id;
    ts->start_utc = start_utc;
    ts->active = true;
    return chosen;
}

bool trip_store_append(trip_store_t *ts, const trip_point_t *pt)
{
    uint8_t buf[POINT_SIZE];
    uint16_t sector;
    uint32_t addr;

    if (!ts->active || (ts->slot < 0) || (pt == NULL)) {
        return false;
    }
    if (ts->written >= (uint16_t)TRIP_POINT_CAPACITY) {
        return false;
    }
    sector = (uint16_t)(ts->written / TRIP_POINTS_PER_SECTOR + 1U);
    while (ts->next_sector <= sector) {
        if (!flash_erase_sector(ts->flash, slot_base((uint8_t)ts->slot) +
                                              (uint32_t)ts->next_sector * FLASH_SECTOR_SIZE)) {
            ts->write_errors++;
            return false;
        }
        ts->next_sector++;
    }

    addr = point_addr((uint8_t)ts->slot, ts->written);
    point_encode(buf, pt);
    if (!flash_program(ts->flash, addr, buf, POINT_SIZE)) {
        ts->write_errors++;
        return false;
    }
    {
        uint8_t verify[POINT_SIZE];
        trip_point_t check;

        if (!flash_read(ts->flash, addr, verify, POINT_SIZE) ||
            !point_decode(verify, &check)) {
            ts->write_errors++;
            return false;
        }
    }
    ts->written++;
    return true;
}

bool trip_store_finish(trip_store_t *ts, uint32_t end_utc, uint32_t distance_m,
                       uint32_t moving_s, uint16_t points, uint16_t max_speed_kmh_x100,
                       uint8_t crash_count)
{
    uint8_t buf[SUM_SIZE];

    if (!ts->active || (ts->slot < 0)) {
        return false;
    }
    summary_encode(buf, ts->trip_id, end_utc, distance_m, moving_s, points, max_speed_kmh_x100,
                   crash_count);
    if (!flash_program(ts->flash, slot_base((uint8_t)ts->slot) + SUM_OFFSET, buf, SUM_SIZE)) {
        ts->write_errors++;
        return false;
    }
    {
        uint8_t verify[SUM_SIZE];
        trip_info_t info;
        memset(&info, 0, sizeof(info));
        if (!flash_read(ts->flash, slot_base((uint8_t)ts->slot) + SUM_OFFSET, verify, SUM_SIZE) ||
            !summary_decode(verify, &info)) {
            ts->write_errors++;
            return false;
        }
    }
    ts->active = false;
    return true;
}

bool trip_store_read_summary(trip_store_t *ts, uint8_t slot, trip_info_t *out)
{
    uint8_t hdr[HDR_SIZE];
    uint8_t sum[SUM_SIZE];
    uint32_t id;
    uint32_t start;
    trip_info_t info;

    if ((slot >= TRIP_SLOT_COUNT) || (out == NULL)) {
        return false;
    }
    if (!flash_read(ts->flash, slot_base(slot) + HDR_OFFSET, hdr, HDR_SIZE) ||
        !header_decode(hdr, &id, &start)) {
        return false;
    }
    memset(&info, 0, sizeof(info));
    info.slot = slot;
    info.trip_id = id;
    info.start_utc = start;
    info.flags = 0U;
    if (flash_read(ts->flash, slot_base(slot) + SUM_OFFSET, sum, SUM_SIZE)) {
        (void)summary_decode(sum, &info);
    }
    *out = info;
    return true;
}

uint8_t trip_store_list(trip_store_t *ts, trip_info_t *out, uint8_t max)
{
    trip_info_t tmp[TRIP_SLOT_COUNT];
    uint8_t found = 0U;
    uint8_t slot;
    uint8_t i;
    uint8_t n;

    for (slot = 0U; slot < TRIP_SLOT_COUNT; slot++) {
        if (trip_store_read_summary(ts, slot, &tmp[found])) {
            found++;
        }
    }
    /* newest first (insertion sort, tiny table) */
    for (i = 1U; i < found; i++) {
        trip_info_t key = tmp[i];
        int j = (int)i - 1;

        while ((j >= 0) && (tmp[j].start_utc < key.start_utc)) {
            tmp[j + 1] = tmp[j];
            j--;
        }
        tmp[j + 1] = key;
    }
    n = (found < max) ? found : max;
    for (i = 0U; i < n; i++) {
        out[i] = tmp[i];
    }
    return n;
}

uint8_t trip_store_read_points(trip_store_t *ts, uint8_t slot, uint16_t first,
                               uint8_t count, trip_point_t *out)
{
    uint8_t i;

    if ((slot >= TRIP_SLOT_COUNT) || (out == NULL) || (first >= (uint16_t)TRIP_POINT_CAPACITY)) {
        return 0U;
    }
    for (i = 0U; i < count; i++) {
        uint32_t index = (uint32_t)first + i;
        uint8_t buf[POINT_SIZE];

        if (index >= (uint32_t)TRIP_POINT_CAPACITY) {
            break;
        }
        if (!flash_read(ts->flash, point_addr(slot, (uint16_t)index), buf, POINT_SIZE)) {
            break;
        }
        if (buf[0] == 0xFFU) { /* erased: end of log */
            break;
        }
        if (!point_decode(buf, &out[i])) {
            break;
        }
    }
    return i;
}

uint16_t trip_store_recover(trip_store_t *ts, uint8_t slot)
{
    uint16_t index = 0U;
    uint16_t sector;

    if (slot >= TRIP_SLOT_COUNT) {
        return 0U;
    }
    for (sector = 1U; sector <= TRIP_POINT_SECTORS; sector++) {
        uint32_t base = slot_base(slot) + POINTS_OFFSET + (uint32_t)(sector - 1U) * FLASH_SECTOR_SIZE;
        uint16_t i;

        if (!flash_read(ts->flash, base, s_sector, FLASH_SECTOR_SIZE)) {
            break;
        }
        for (i = 0U; i < TRIP_POINTS_PER_SECTOR; i++) {
            trip_point_t pt;

            if (s_sector[i * POINT_SIZE] == 0xFFU) {
                return index;
            }
            if (!point_decode(&s_sector[i * POINT_SIZE], &pt)) {
                return index;
            }
            index++;
        }
    }
    return index;
}
