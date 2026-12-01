#include "trip_stats.h"

#include <math.h>
#include <string.h>

#define EARTH_RADIUS_M 6371000.0

static double deg_to_rad(double deg)
{
    return deg * (3.14159265358979323846 / 180.0);
}

double geo_distance_m(int32_t lat1_e7, int32_t lon1_e7, int32_t lat2_e7, int32_t lon2_e7)
{
    double lat1 = (double)lat1_e7 / 1.0e7;
    double lon1 = (double)lon1_e7 / 1.0e7;
    double lat2 = (double)lat2_e7 / 1.0e7;
    double lon2 = (double)lon2_e7 / 1.0e7;
    double dlat = deg_to_rad(lat2 - lat1);
    double dlon = deg_to_rad(lon2 - lon1);
    double a = sin(dlat / 2.0) * sin(dlat / 2.0) +
               cos(deg_to_rad(lat1)) * cos(deg_to_rad(lat2)) *
               sin(dlon / 2.0) * sin(dlon / 2.0);

    if (a < 0.0) {
        a = 0.0;
    }
    return 2.0 * EARTH_RADIUS_M * asin(sqrt(a));
}

void trip_stats_begin(trip_stats_t *st, uint32_t start_utc, uint32_t now_ms)
{
    memset(st, 0, sizeof(*st));
    st->start_utc = start_utc;
    st->last_tick_ms = now_ms;
}

void trip_stats_pause(trip_stats_t *st, uint32_t now_ms)
{
    (void)st;
    (void)now_ms;
}

void trip_stats_resume(trip_stats_t *st, uint32_t now_ms)
{
    st->last_tick_ms = now_ms;
    st->has_anchor = false; /* never bridge the pause gap */
}

void trip_stats_tick(trip_stats_t *st, uint32_t now_ms)
{
    uint32_t delta = now_ms - st->last_tick_ms;

    if (delta > 0U) {
        if (delta > 5000U) {
            delta = 5000U; /* debugger halt guard */
        }
        if (st->active_ms <= (UINT32_MAX - delta)) {
            st->active_ms += delta;
        }
    }
    st->last_tick_ms = now_ms;
}

bool trip_stats_add_fix(trip_stats_t *st, const gps_fix_t *fix, uint32_t *out_delta_m)
{
    double dt = 1.0;

    if (out_delta_m != NULL) {
        *out_delta_m = 0U;
    }
    if ((st == NULL) || (fix == NULL) || !fix->valid) {
        return false;
    }

    if (st->has_anchor && (fix->utc != 0U) && (st->anchor_utc != 0U)) {
        if (fix->utc <= st->anchor_utc) {
            st->rejected_duplicates++;
            return false;
        }
        dt = (double)(fix->utc - st->anchor_utc);
    }

    st->points++;
    st->speed_sum_kmh_x100 += fix->speed_kmh_x100;
    if (fix->speed_kmh_x100 > st->max_speed_kmh_x100) {
        st->max_speed_kmh_x100 = fix->speed_kmh_x100;
    }

    if (!st->has_anchor) {
        st->anchor_lat_e7 = fix->lat_e7;
        st->anchor_lon_e7 = fix->lon_e7;
        st->anchor_utc = fix->utc;
        st->has_anchor = true;
        return true;
    }

    if (dt > (double)TRIP_MAX_GAP_S) {
        /* New segment: the straight line across the gap must not be added. */
        st->anchor_lat_e7 = fix->lat_e7;
        st->anchor_lon_e7 = fix->lon_e7;
        st->anchor_utc = fix->utc;
        return true;
    }

    if (fix->speed_kmh_x100 < TRIP_MIN_MOVING_KMH_X100) {
        /* Standing still: keep the anchor so slow drift never accumulates. */
        return true;
    }

    {
        double dist = geo_distance_m(st->anchor_lat_e7, st->anchor_lon_e7,
                                     fix->lat_e7, fix->lon_e7);
        double allowed = (TRIP_MAX_SPEED_MPS * dt) + 10.0;

        if (dist > allowed) {
            st->rejected_jumps++;
            st->rejected_implausible++;
            st->anchor_lat_e7 = fix->lat_e7;
            st->anchor_lon_e7 = fix->lon_e7;
            st->anchor_utc = fix->utc;
            return false;
        }
        if (dist * 100.0 >= (double)TRIP_DEADBAND_CM) {
            uint32_t add_cm = (uint32_t)(dist * 100.0 + 0.5);
            uint32_t old_m = st->distance_m;

            st->distance_cm += add_cm;
            st->distance_m = st->distance_cm / 100U;
            if (out_delta_m != NULL) {
                *out_delta_m = st->distance_m - old_m;
            }
            if (st->moving_ms <= (UINT32_MAX - (uint32_t)(dt * 1000.0))) {
                st->moving_ms += (uint32_t)(dt * 1000.0);
            }
            st->anchor_lat_e7 = fix->lat_e7;
            st->anchor_lon_e7 = fix->lon_e7;
            st->anchor_utc = fix->utc;
        }
    }
    return true;
}

uint16_t trip_stats_avg_speed_x100(const trip_stats_t *st)
{
    uint64_t v;

    if ((st == NULL) || (st->active_ms == 0U)) {
        return 0U;
    }
    /* km/h * 100 = (m / ms) * 3,600,000 */
    v = (uint64_t)st->distance_m * 360000U;
    v /= (uint64_t)st->active_ms;
    if (v > 0xFFFFU) {
        v = 0xFFFFU;
    }
    return (uint16_t)v;
}

uint32_t trip_stats_avg_pace_sec_km(const trip_stats_t *st)
{
    uint16_t avg = trip_stats_avg_speed_x100(st);

    if (avg < 50U) {
        return 0U;
    }
    return (uint32_t)(360000U / (uint32_t)avg);
}
