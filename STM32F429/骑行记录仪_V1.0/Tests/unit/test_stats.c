#include "test_util.h"

#include "trip_stats.h"

static void add(gps_fix_t *f, int32_t lat, int32_t lon, uint16_t speed, uint32_t utc)
{
    f->valid = true;
    f->lat_e7 = lat;
    f->lon_e7 = lon;
    f->speed_kmh_x100 = speed;
    f->utc = utc;
}

void test_stats(void)
{
    trip_stats_t st;
    gps_fix_t f;
    uint32_t delta;

    /* 0.001 degree of latitude is about 111.2 m */
    CHECK_NEAR(geo_distance_m(310000000, 1210000000, 310010000, 1210000000), 111.19, 0.5);
    CHECK_NEAR(geo_distance_m(310000000, 1210000000, 310000000, 1210000000), 0.0, 0.001);
    CHECK_NEAR(geo_distance_m(0, 0, 0, 10000000), 111194.9, 5.0);

    trip_stats_begin(&st, 1000U, 0U);
    memset(&f, 0, sizeof(f));

    add(&f, 310000000, 1210000000, 2000U, 1000U);
    CHECK(trip_stats_add_fix(&st, &f, &delta));
    CHECK_EQ_I(delta, 0);
    CHECK_EQ_I(st.points, 1);

    /* 4000 ms of active time */
    trip_stats_tick(&st, 4000U);
    CHECK_EQ_I(st.active_ms, 4000);

    /* ten samples, each 11.1 m north, one per second */
    {
        int i;

            for (i = 1; i <= 10; i++) {
            add(&f, 310000000 + i * 1000, 1210000000, 2000U, 1000U + (uint32_t)i);
            CHECK(trip_stats_add_fix(&st, &f, &delta));
            CHECK(delta > 0U);
        }
    }
    CHECK_NEAR(st.distance_m, 111.19, 1.0);
    CHECK_EQ_I(st.rejected_jumps, 0);
    CHECK_EQ_I(st.rejected_duplicates, 0);

    /* duplicate timestamp is rejected */
    add(&f, 3100010000, 1210000000, 2000U, 1010U);
    CHECK(!trip_stats_add_fix(&st, &f, &delta));
    CHECK_EQ_I(st.rejected_duplicates, 1);

    /* implausible jump: 1.1 km in one second */
    add(&f, 310100000, 1210000000, 2000U, 1020U);
    CHECK(!trip_stats_add_fix(&st, &f, &delta));
    CHECK_EQ_I(st.rejected_jumps, 1);

    /* a gap longer than 10 s starts a new segment without distance */
    {
        uint32_t before = st.distance_m;

        add(&f, 310500000, 1210000000, 2000U, 1100U);
        CHECK(trip_stats_add_fix(&st, &f, &delta));
        CHECK_EQ_I(st.distance_m, before);
    }

    /* pause / resume: the straight line across the pause is never counted */
    {
        uint32_t before = st.distance_m;

        trip_stats_pause(&st, 5000U);
        trip_stats_resume(&st, 8000U);
        add(&f, 311000000, 1215000000, 2000U, 1150U);
        CHECK(trip_stats_add_fix(&st, &f, &delta));
        CHECK_EQ_I(st.distance_m, before);
    }

    /* stationary noise adds no distance */
    {
        uint32_t before = st.distance_m;
        int i;

        for (i = 0; i < 20; i++) {
            add(&f, 311000000 + (i % 3) * 3000, 1215000000 + (i % 5) * 2000, 0U, 1200U + (uint32_t)i);
            (void)trip_stats_add_fix(&st, &f, &delta);
        }
        CHECK_EQ_I(st.distance_m, before);
    }

    /* mean speed uses distance / active time */
    {
        trip_stats_t fresh;

        trip_stats_begin(&fresh, 0U, 0U);
        fresh.distance_m = 1000U;
        fresh.active_ms = 300000U; /* 5 minutes */
        CHECK_EQ_I(trip_stats_avg_speed_x100(&fresh), 1200); /* 12 km/h */
        CHECK_EQ_I(trip_stats_avg_pace_sec_km(&fresh), 300);
    }
}
