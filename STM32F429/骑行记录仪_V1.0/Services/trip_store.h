/**
 * @file    trip_store.h
 * @brief   Append-only trip log in the low 16 MiB of the W25Q256.
 *
 * Flash map
 *   0x000000  config slot A (4 KiB)
 *   0x001000  config slot B (4 KiB)
 *   0x00F000  event log (4 KiB)
 *   0x010000  trip slot 0  ... 15 slots of 1 MiB
 *
 * Trip slot layout
 *   0x000  TripHeader   (32 B)
 *   0x040  TripSummary  (32 B, written at STOP)
 *   0x1000 TrackPoint[] (32 B records, 8 per 256 B page, 128 per sector)
 *
 * A record is page aligned in size (32 B), so a page program never crosses a
 * 256-byte page and a reset can damage at most the record being written.
 */
#ifndef TRIP_STORE_H
#define TRIP_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_if.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TRIP_BASE_ADDR 0x00010000UL
#define TRIP_SLOT_SIZE 0x00100000UL
#define TRIP_SLOT_COUNT 15U

#define TRIP_POINTS_PER_SECTOR 128U
#define TRIP_POINT_SECTORS 255U
#define TRIP_POINT_CAPACITY (TRIP_POINTS_PER_SECTOR * TRIP_POINT_SECTORS)

#define TRIP_INFO_FLAG_SUMMARY 0x01U

typedef struct {
    uint32_t t_offset_s;
    int32_t  lat_e7;
    int32_t  lon_e7;
    uint16_t speed_kmh_x100;
    uint8_t  tag;   /**< 0 normal, 1 crash marker */
    uint8_t  flags; /**< bit0 valid */
} trip_point_t;

typedef struct {
    uint8_t  slot;
    uint8_t  flags;
    uint8_t  crash_count;
    uint16_t points;
    uint16_t max_speed_kmh_x100;
    uint32_t trip_id;
    uint32_t start_utc;
    uint32_t distance_m;
    uint32_t moving_s;
} trip_info_t;

typedef struct {
    flash_if_t *flash;
    int8_t      slot;
    uint16_t    written;
    uint16_t    next_sector;
    uint32_t    trip_id;
    uint32_t    start_utc;
    bool        active;
    uint32_t    write_errors;
} trip_store_t;

void trip_store_init(trip_store_t *ts, flash_if_t *flash);

/** Scan the 15 slots; returns the number of trips found. */
uint8_t trip_store_scan(trip_store_t *ts);

/**
 * Start a new trip in a free or oldest slot.
 * @return slot index, or -1 on flash failure
 */
int trip_store_begin(trip_store_t *ts, uint32_t trip_id, uint32_t start_utc, uint32_t start_ms);

/** Append one point; returns false when the slot is full or the write failed. */
bool trip_store_append(trip_store_t *ts, const trip_point_t *pt);

/** Write the summary record and close the trip. */
bool trip_store_finish(trip_store_t *ts, uint32_t end_utc, uint32_t distance_m,
                       uint32_t moving_s, uint16_t points, uint16_t max_speed_kmh_x100,
                       uint8_t crash_count);

/** Fill up to max entries, newest first. @return entry count. */
uint8_t trip_store_list(trip_store_t *ts, trip_info_t *out, uint8_t max);

bool trip_store_read_summary(trip_store_t *ts, uint8_t slot, trip_info_t *out);

/** Read up to count points starting at index first. @return points read. */
uint8_t trip_store_read_points(trip_store_t *ts, uint8_t slot, uint16_t first,
                               uint8_t count, trip_point_t *out);

/** Count valid points of a slot after an interrupted recording. */
uint16_t trip_store_recover(trip_store_t *ts, uint8_t slot);

uint16_t trip_store_capacity(void);

#ifdef __cplusplus
}
#endif

#endif /* TRIP_STORE_H */
