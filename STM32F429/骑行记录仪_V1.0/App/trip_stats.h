/**
 * @file    trip_stats.h
 * @brief   Distance / time / speed accumulation with plausibility checks.
 *
 * Time bases:
 *  - active_ms is driven by the monotonic tick and only grows in RECORDING.
 *  - distance is driven by consecutive valid GNSS points and their UTC time.
 *  - a pause breaks the geometric chain: the first point after RESUME is a new
 *    anchor and never contributes the straight line across the pause.
 */
#ifndef TRIP_STATS_H
#define TRIP_STATS_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Below this speed the position is considered noise (1.0 km/h). */
#define TRIP_MIN_MOVING_KMH_X100 100U
/** Positions closer than this are not accumulated yet (dead band). */
#define TRIP_DEADBAND_CM 200U
/** A gap longer than this starts a new segment without distance. */
#define TRIP_MAX_GAP_S 10U
/** Hard plausibility limit for cycling (m/s). */
#define TRIP_MAX_SPEED_MPS 25.0

typedef struct {
    uint32_t distance_m;
    uint32_t distance_cm; /* centimetre accumulator, avoids per-point truncation */
    uint32_t active_ms;
    uint32_t moving_ms;
    uint32_t points;
    uint32_t start_utc;
    uint32_t max_speed_kmh_x100;
    uint32_t speed_sum_kmh_x100; /* for the mean over valid points */

    int32_t  anchor_lat_e7;
    int32_t  anchor_lon_e7;
    uint32_t anchor_utc;
    bool     has_anchor;

    uint32_t last_tick_ms;
    uint32_t rejected_jumps;
    uint32_t rejected_duplicates;
    uint32_t rejected_implausible;
} trip_stats_t;

void trip_stats_begin(trip_stats_t *st, uint32_t start_utc, uint32_t now_ms);
void trip_stats_pause(trip_stats_t *st, uint32_t now_ms);
void trip_stats_resume(trip_stats_t *st, uint32_t now_ms);

/** Accumulate active time between two ticks (call at 1 Hz or finer). */
void trip_stats_tick(trip_stats_t *st, uint32_t now_ms);

/**
 * Feed one valid GNSS fix.
 * @param out_delta_m optional distance added by this point
 * @return true when the point was accepted as part of the track
 */
bool trip_stats_add_fix(trip_stats_t *st, const gps_fix_t *fix, uint32_t *out_delta_m);

uint16_t trip_stats_avg_speed_x100(const trip_stats_t *st);
uint32_t trip_stats_avg_pace_sec_km(const trip_stats_t *st);

/** Great-circle distance in metres (Haversine, double precision). */
double geo_distance_m(int32_t lat1_e7, int32_t lon1_e7, int32_t lat2_e7, int32_t lon2_e7);

#ifdef __cplusplus
}
#endif

#endif /* TRIP_STATS_H */
