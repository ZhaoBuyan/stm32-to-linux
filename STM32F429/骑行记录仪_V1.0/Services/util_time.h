/**
 * @file    util_time.h
 * @brief   UTC <-> civil date conversions and small formatting helpers.
 *
 * The MCU keeps two independent time bases:
 *  - a monotonic millisecond tick (HAL_GetTick) used for durations/timeouts;
 *  - an absolute UTC epoch (GPS UTC or RTC) used for timestamps only.
 */
#ifndef UTIL_TIME_H
#define UTIL_TIME_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t year;   /**< full year, e.g. 2026 */
    uint8_t  month;  /**< 1..12 */
    uint8_t  day;    /**< 1..31 */
    uint8_t  hour;   /**< 0..23 */
    uint8_t  minute; /**< 0..59 */
    uint8_t  second; /**< 0..59 */
} utc_time_t;

/** Days since 1970-01-01 for a proleptic Gregorian date (Hinnant algorithm). */
int64_t time_days_from_civil(int32_t y, uint32_t m, uint32_t d);

/** Inverse of time_days_from_civil(). */
void time_civil_from_days(int64_t z, int32_t *y, uint32_t *m, uint32_t *d);

/** Convert a UTC calendar time to epoch seconds. Returns 0 on invalid input. */
uint32_t time_utc_to_epoch(const utc_time_t *t);

/** Convert epoch seconds to a UTC calendar time. */
void time_epoch_to_utc(uint32_t epoch, utc_time_t *out);

/** True when (y, m, d) is a valid Gregorian calendar date. */
bool time_date_is_valid(int32_t y, uint32_t m, uint32_t d);

/**
 * Format seconds as "H:MM:SS" or "MM:SS" into buf.
 * @return number of characters written (without NUL), 0 if buf too small.
 */
int time_format_hms(uint32_t seconds, char *buf, int cap);

/** Format a pace in seconds per km as "M'SS\"" into buf. */
int time_format_pace(uint32_t sec_per_km, char *buf, int cap);

#ifdef __cplusplus
}
#endif

#endif /* UTIL_TIME_H */
