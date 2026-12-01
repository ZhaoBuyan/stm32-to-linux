#include <stdio.h>
#include <string.h>

#include "app_controller.h"
#include "event_store.h"
#include "fake_platform.h"
#include "flash_ram.h"
#include "test_util.h"

static proto_frame_t g_resp;
static bool g_got;

static void capture(const proto_frame_t *f, void *ctx)
{
    (void)ctx;
    g_resp = *f;
    g_got = true;
}

static int build_rmc(char *out, size_t cap, const char *time, char status, const char *lat,
                     char ns, const char *lon, char ew, const char *speed, const char *course,
                     const char *date)
{
    char body[128];
    int n;
    uint8_t sum = 0U;
    size_t i;

    n = snprintf(body, sizeof(body), "GPRMC,%s,%c,%s,%c,%s,%c,%s,%s,%s,,,A", time, status, lat, ns,
                 lon, ew, speed, course, date);
    if (n <= 0) {
        return 0;
    }
    for (i = 0U; i < strlen(body); i++) {
        sum ^= (uint8_t)body[i];
    }
    n = snprintf(out, cap, "$%s*%02X\r\n", body, sum);
    return n;
}

static void feed_gps(app_t *app, fake_plat_t *fp, const char *line)
{
    app_feed_gps(app, (const uint8_t *)line, (uint16_t)strlen(line), fp->now_ms);
}

static bool pc_send(app_t *app, fake_plat_t *fp, uint8_t cmd, uint8_t seq, const uint8_t *payload,
                    uint16_t len)
{
    uint8_t frame[96];
    uint16_t n = proto_encode(cmd, seq, payload, len, frame, sizeof(frame));
    proto_parser_t pp;

    if (n == 0U) {
        return false;
    }
    fake_uart_clear(fp);
    g_got = false;
    app_feed_pc(app, frame, n, fp->now_ms);
    proto_init(&pp, capture, NULL);
    proto_feed(&pp, fp->uart_tx, fp->uart_len, fp->now_ms);
    return g_got;
}

void test_app(void)
{
    fake_plat_t fp;
    flash_ram_t ram;
    flash_if_t flash;
    app_t app;
    char line[160];
    uint32_t t0;

    fake_plat_init(&fp);
    CHECK(flash_ram_init(&ram, 16U * 1024U * 1024U));
    flash_ram_bind(&ram, &flash);
    fake_set_accel_g(&fp, 0.0, 0.0, 1.0);
    fake_set_gyro_dps(&fp, 0.0, 0.0, 0.0);

    app_init(&app, fake_plat_if(&fp), &flash);
    CHECK_EQ_I(app.state, APP_READY);
    CHECK(app.health.flash_ok);
    CHECK(app.health.mpu_ok);
    CHECK_EQ_I(app.gps_state, GPS_ST_NO_DATA);
    t0 = fp.now_ms;

    /* ---------------- GNSS ---------------- */
    (void)build_rmc(line, sizeof(line), "120000.00", 'A', "3112.3456", 'N', "12123.4567", 'E',
                    "10.00", "090.0", "150726");
    feed_gps(&app, &fp, line);
    CHECK_EQ_I(app.state, APP_READY);
    CHECK_EQ_I(app.gps_state, GPS_ST_VALID);
    CHECK_EQ_I(app.fix.utc, 1784116800U);
    CHECK_EQ_I(app.fix.speed_kmh_x100, 1852U);
    CHECK(fp.rtc_epoch == 1784116800U);

    /* corrupted sentence must not change the fix */
    {
        char broken[160];
        uint32_t utc = app.fix.utc;
        uint32_t bad = app.gps_bad;

        (void)build_rmc(broken, sizeof(broken), "120001.00", 'A', "3112.3500", 'N', "12123.4567",
                        'E', "10.00", "090.0", "150726");
        broken[strlen(broken) - 4] = '0';
        feed_gps(&app, &fp, broken);
        CHECK_EQ_I(app.fix.utc, utc);
        CHECK_EQ_I(app.gps_bad, bad + 1U);
    }

    /* ---------------- start / record ---------------- */
    CHECK(pc_send(&app, &fp, CMD_START_TRIP, 1U, NULL, 0U));
    CHECK_EQ_I(g_resp.cmd, (uint8_t)(CMD_START_TRIP | 0x80U));
    CHECK_EQ_I(g_resp.payload[0], RES_OK);
    CHECK_EQ_I(app.state, APP_RECORDING);
    CHECK_EQ_I(app.trip_slot, 0);

    /* duplicate START is refused, the trip is not restarted */
    CHECK(pc_send(&app, &fp, CMD_START_TRIP, 2U, NULL, 0U));
    CHECK_EQ_I(g_resp.payload[0], RES_BAD_STATE);

    fp.now_ms += 1000U;
    (void)build_rmc(line, sizeof(line), "120001.00", 'A', "3112.3556", 'N', "12123.4567", 'E',
                    "20.00", "090.0", "150726");
    feed_gps(&app, &fp, line);
    CHECK_EQ_I(app.logged_points, 1U);
    CHECK_EQ_I(app.stats.distance_m, 0U); /* the first fix after START is the anchor */

    fp.now_ms += 1000U;
    (void)build_rmc(line, sizeof(line), "120002.00", 'A', "3112.3667", 'N', "12123.4567", 'E',
                    "20.00", "090.0", "150726");
    feed_gps(&app, &fp, line);
    CHECK(app.stats.distance_m > 10U);

    /* ---------------- status frame ---------------- */
    CHECK(pc_send(&app, &fp, CMD_GET_STATUS, 3U, NULL, 0U));
    CHECK_EQ_I(g_resp.len, 39); /* result byte + 38 byte status */
    CHECK_EQ_I(g_resp.payload[0], RES_OK);
    CHECK_EQ_I(g_resp.payload[1], APP_RECORDING);
    CHECK_EQ_I(g_resp.payload[2], GPS_ST_VALID);
    {
        uint32_t dist = (uint32_t)g_resp.payload[11] | ((uint32_t)g_resp.payload[12] << 8) |
                        ((uint32_t)g_resp.payload[13] << 16) | ((uint32_t)g_resp.payload[14] << 24);

        CHECK_EQ_I(dist, app.stats.distance_m);
    }

    /* ---------------- pause / resume / stop ---------------- */
    CHECK(pc_send(&app, &fp, CMD_PAUSE_TRIP, 4U, NULL, 0U));
    CHECK_EQ_I(app.state, APP_PAUSED);
    {
        uint32_t dist = app.stats.distance_m;

        fp.now_ms += 1000U;
        (void)build_rmc(line, sizeof(line), "120003.00", 'A', "3112.5000", 'N', "12123.4567", 'E',
                        "20.00", "090.0", "150726");
        feed_gps(&app, &fp, line);
        CHECK_EQ_I(app.stats.distance_m, dist);
    }
    CHECK(pc_send(&app, &fp, CMD_RESUME_TRIP, 5U, NULL, 0U));
    CHECK_EQ_I(app.state, APP_RECORDING);

    fp.now_ms += 1000U;
    (void)build_rmc(line, sizeof(line), "120004.00", 'A', "3112.5111", 'N', "12123.4567", 'E',
                    "20.00", "090.0", "150726");
    feed_gps(&app, &fp, line);
    fp.now_ms += 1000U;
    (void)build_rmc(line, sizeof(line), "120005.00", 'A', "3112.5222", 'N', "12123.4567", 'E',
                    "20.00", "090.0", "150726");
    feed_gps(&app, &fp, line);

    CHECK(pc_send(&app, &fp, CMD_STOP_TRIP, 6U, NULL, 0U));
    CHECK_EQ_I(g_resp.payload[0], RES_OK);
    CHECK_EQ_I(app.state, APP_READY);
    CHECK_EQ_I(app.trip_count, 1U);

    /* ---------------- history ---------------- */
    CHECK(pc_send(&app, &fp, CMD_LIST_TRIPS, 7U, NULL, 0U));
    CHECK_EQ_I(g_resp.payload[0], RES_OK);
    CHECK_EQ_I(g_resp.payload[1], 1);
    CHECK_EQ_I(g_resp.payload[2], 0); /* slot */
    {
        uint32_t dist = (uint32_t)g_resp.payload[8] | ((uint32_t)g_resp.payload[9] << 8) |
                        ((uint32_t)g_resp.payload[10] << 16) | ((uint32_t)g_resp.payload[11] << 24);

        CHECK(dist > 0U);
    }

    {
        uint8_t req[4] = {0U, 0U, 0U, 3U};

        CHECK(pc_send(&app, &fp, CMD_READ_TRIP_CHUNK, 8U, req, sizeof(req)));
        CHECK_EQ_I(g_resp.payload[0], RES_OK);
        CHECK_EQ_I(g_resp.payload[1], 0);
        CHECK(g_resp.payload[4] >= 3U);
        CHECK_EQ_I(g_resp.len, 5U + 15U * g_resp.payload[4]);
    }

    {
        uint8_t req[1] = {0U};

        CHECK(pc_send(&app, &fp, CMD_GET_TRIP_SUMMARY, 9U, req, 1U));
        CHECK_EQ_I(g_resp.len, 15); /* result + 14 */
        CHECK_EQ_I(g_resp.payload[1], 0);
    }

    /* ---------------- reboot persistence ---------------- */
    {
        app_t app2;

        app_init(&app2, fake_plat_if(&fp), &flash);
        CHECK_EQ_I(app2.trip_count, 1U);
    }

    /* ---------------- stale GNSS does not fault the device ---------------- */
    {
        app_state_t before = app.state;

        fp.now_ms += 10000U;
        app_poll(&app, fp.now_ms);
        app_poll(&app, fp.now_ms + 1000U);
        CHECK_EQ_I(app.gps_state, GPS_ST_STALE);
        CHECK_EQ_I(app.state, before);
        CHECK(app.toast[0] != '\0');
    }
    (void)t0;

    /* ---------------- crash confirm ---------------- */
    fake_set_accel_g(&fp, 0.0, 0.0, 3.5);
    {
        int i;

        for (i = 0; i < 6; i++) {
            fp.now_ms += 20U;
            app_poll(&app, fp.now_ms);
        }
    }
    CHECK(app.crash_pending);
    app_on_ec11(&app, EC11_EV_PRESS, fp.now_ms);
    CHECK(!app.crash_pending);
    CHECK_EQ_I(app.crash_count, 1);
    CHECK_EQ_I(event_store_count(&flash), 1);
    fake_set_accel_g(&fp, 0.0, 0.0, 1.0);

    /* ---------------- UI composition + render ---------------- */
    {
        ui_model_t m;

        app_compose_ui(&app, &m, fp.now_ms);
        CHECK_EQ_I(m.page, UI_PAGE_DASHBOARD);
        CHECK_EQ_I(m.trip_count, 1U);
        CHECK(m.cfg != NULL);
        fp.now_ms += 100U;
        app_poll(&app, fp.now_ms);
        CHECK(fp.fb_presents > 0U);
    }

    /* ---------------- PC robustness ---------------- */
    {
        uint8_t frame[16];
        uint16_t n = proto_encode(0x77U, 1U, NULL, 0U, frame, sizeof(frame));

        fake_uart_clear(&fp);
        app_feed_pc(&app, frame, n, fp.now_ms);
        CHECK_EQ_I(app.pc_errors, 1U); /* unknown command answered with BAD_PARAM */
    }

    flash_ram_free(&ram);
}
