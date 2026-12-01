#include "test_util.h"

#include "config_store.h"
#include "event_store.h"
#include "flash_ram.h"
#include "trip_store.h"

static bool cfg_equal(const app_config_t *a, const app_config_t *b)
{
    return (a->brightness == b->brightness) && (a->gps_timeout_s == b->gps_timeout_s) &&
           (a->log_interval_s == b->log_interval_s) && (a->speed_unit == b->speed_unit) &&
           (a->crash_sensitivity == b->crash_sensitivity) && (a->flags == b->flags);
}

void test_storage(void)
{
    flash_ram_t ram;
    flash_if_t flash;
    config_store_t cs;
    trip_store_t ts;
    app_config_t cfg;
    app_config_t loaded;

    CHECK(flash_ram_init(&ram, 16U * 1024U * 1024U));
    flash_ram_bind(&ram, &flash);

    /* ---------------- configuration ---------------- */
    config_store_init(&cs);
    CHECK(!config_store_load(&flash, &cs));
    CHECK_EQ_I(cs.cfg.brightness, 80);
    CHECK(!cs.valid);
    CHECK_EQ_I(cs.slot, 1); /* first save must target slot A */

    app_config_defaults(&cfg);
    cfg.brightness = 42U;
    cfg.log_interval_s = 2U;
    cfg.crash_sensitivity = 3U;
    CHECK(config_store_save(&flash, &cs, &cfg));
    CHECK_EQ_I(cs.seq, 1);
    CHECK_EQ_I(cs.slot, 0);

    config_store_init(&cs);
    CHECK(config_store_load(&flash, &cs));
    CHECK_EQ_I(cs.seq, 1);
    CHECK(cfg_equal(&cs.cfg, &cfg));

    /* second save alternates to slot B */
    cfg.brightness = 55U;
    CHECK(config_store_save(&flash, &cs, &cfg));
    CHECK_EQ_I(cs.seq, 2);
    CHECK_EQ_I(cs.slot, 1);

    config_store_init(&cs);
    CHECK(config_store_load(&flash, &cs));
    CHECK_EQ_I(cs.cfg.brightness, 55);

    /* corrupting the newest record falls back to the previous one */
    {
        uint8_t bad[CONFIG_RECORD_SIZE];

        memset(bad, 0x00, sizeof(bad));
        CHECK(flash_program(&flash, CONFIG_SLOT_B, bad, sizeof(bad)));
        config_store_init(&cs);
        CHECK(config_store_load(&flash, &cs));
        CHECK_EQ_I(cs.seq, 1);
        CHECK_EQ_I(cs.cfg.brightness, 42);

        /* both slots invalid: defaults, and the next save must still work */
        CHECK(flash_program(&flash, CONFIG_SLOT_A, bad, sizeof(bad)));
        config_store_init(&cs);
        CHECK(!config_store_load(&flash, &cs));
        app_config_defaults(&loaded);
        CHECK(cfg_equal(&cs.cfg, &loaded));
        CHECK(config_store_save(&flash, &cs, &loaded));
    }

    /* ---------------- trips ---------------- */
    trip_store_init(&ts, &flash);
    CHECK_EQ_I(trip_store_scan(&ts), 0); /* no trip metadata has been written yet */
    CHECK_EQ_I(ts.active, 0);

    {
        trip_point_t pt;
        int slot = trip_store_begin(&ts, 1001U, 1735689600U, 1000U);

        CHECK_EQ_I(slot, 0);
        CHECK(ts.active);
        memset(&pt, 0, sizeof(pt));
        pt.lat_e7 = 311234560;
        pt.lon_e7 = 1212345670;
        pt.flags = 0x01U;
        pt.speed_kmh_x100 = 1234U;
        pt.t_offset_s = 0U;
        CHECK(trip_store_append(&ts, &pt));

        pt.lat_e7 = 311234660;
        pt.t_offset_s = 1U;
        CHECK(trip_store_append(&ts, &pt));

        CHECK(trip_store_finish(&ts, 1735689610U, 111U, 10U, 2U, 1234U, 1U));
        CHECK(!ts.active);
    }

    {
        trip_info_t info;
        trip_info_t list[TRIP_SLOT_COUNT];

        CHECK(trip_store_read_summary(&ts, 0U, &info));
        CHECK_EQ_I(info.trip_id, 1001);
        CHECK_EQ_I(info.start_utc, 1735689600U);
        CHECK_EQ_I(info.distance_m, 111);
        CHECK_EQ_I(info.points, 2);
        CHECK_EQ_I(info.max_speed_kmh_x100, 1234);
        CHECK_EQ_I(info.crash_count, 1);
        CHECK((info.flags & TRIP_INFO_FLAG_SUMMARY) != 0U);

        CHECK_EQ_I(trip_store_list(&ts, list, TRIP_SLOT_COUNT), 1);
        CHECK_EQ_I(list[0].slot, 0);

        {
            trip_point_t pts[4];
            uint8_t n = trip_store_read_points(&ts, 0U, 0U, 4U, pts);

            CHECK_EQ_I(n, 2);
            CHECK_EQ_I(pts[0].lat_e7, 311234560);
            CHECK_EQ_I(pts[1].t_offset_s, 1);
            CHECK_EQ_I((pts[0].flags & 0x01U), 1U);
        }
    }

    /* persistence across a simulated reboot */
    trip_store_init(&ts, &flash);
    {
        trip_info_t list[TRIP_SLOT_COUNT];

        CHECK_EQ_I(trip_store_list(&ts, list, TRIP_SLOT_COUNT), 1);
    }

    /* interrupted recording is recovered from the header */
    {
        trip_point_t pt;
        int slot = trip_store_begin(&ts, 1002U, 1735689700U, 2000U);

        CHECK(slot >= 0);
        memset(&pt, 0, sizeof(pt));
        pt.flags = 0x01U;
        {
            int i;

            for (i = 0; i < 5; i++) {
                pt.t_offset_s = (uint32_t)i;
                pt.lat_e7 = 311234560 + i * 100;
                pt.lon_e7 = 1212345670;
                CHECK(trip_store_append(&ts, &pt));
            }
        }
        trip_store_init(&ts, &flash);
        CHECK_EQ_I(trip_store_recover(&ts, (uint8_t)slot), 5);
    }

    /* a point written across the 203-record sector boundary stays readable */
    {
        trip_point_t pt;
        trip_point_t readback[3];
        int slot = trip_store_begin(&ts, 1003U, 1735689800U, 3000U);

        CHECK(slot >= 0);
        memset(&pt, 0, sizeof(pt));
        pt.flags = 0x01U;
        {
            int i;

            for (i = 0; i < 210; i++) {
                bool ok;

                pt.t_offset_s = (uint32_t)i;
                pt.lat_e7 = 310000000 + i;
                pt.lon_e7 = 1210000000;
                ok = trip_store_append(&ts, &pt);
                if (!ok) {
                    printf("  DBG append failed i=%d written=%u slot=%d next=%u errs=%u\n",
                           i, ts.written, ts.slot, ts.next_sector, ts.write_errors);
                }
                CHECK(ok);
            }
        }
        CHECK_EQ_I(trip_store_read_points(&ts, (uint8_t)slot, 200U, 3U, readback), 3);
        CHECK_EQ_I(readback[0].t_offset_s, 200);
        CHECK_EQ_I(readback[2].lat_e7, 310000202);
    }

    /* slot rotation: the 16th trip overwrites the oldest slot */
    {
        int i;
        int last_slot = -1;

        for (i = 0; i < 16; i++) {
            trip_point_t pt;

            last_slot = trip_store_begin(&ts, 2000U + (uint32_t)i, 1735690000U + (uint32_t)i * 100U, 0U);
            CHECK(last_slot >= 0);
            memset(&pt, 0, sizeof(pt));
            pt.flags = 0x01U;
            CHECK(trip_store_append(&ts, &pt));
            CHECK(trip_store_finish(&ts, 1735690000U + (uint32_t)i * 100U + 60U, 10U, 60U, 1U, 500U, 0U));
        }
        CHECK_EQ_I(last_slot, 3); /* slots 0..2 were already taken, slot 3 is the oldest */
    }

    /* ---------------- event log ---------------- */
    CHECK_EQ_I(event_store_count(&flash), 0);
    CHECK(event_store_append(&flash, EVENT_TYPE_CRASH, 3U, 312U, 1735690500U));
    CHECK(event_store_append(&flash, EVENT_TYPE_FLASH_FAULT, 2U, 0U, 1735690600U));
    CHECK(event_store_append(&flash, EVENT_TYPE_CRASH, 3U, 287U, 1735690700U));
    CHECK_EQ_I(event_store_count(&flash), 3);
    {
        event_record_t evs[4];
        uint8_t n = event_store_list(&flash, evs, 4U);

        CHECK_EQ_I(n, 3);
        CHECK_EQ_I(evs[0].utc, 1735690700U);
        CHECK_EQ_I(evs[0].value, 287);
        CHECK_EQ_I(evs[2].type, EVENT_TYPE_CRASH);
    }

    flash_ram_free(&ram);
}
