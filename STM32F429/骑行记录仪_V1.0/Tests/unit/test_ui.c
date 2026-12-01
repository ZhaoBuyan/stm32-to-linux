#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "test_util.h"
#include "gfx.h"
#include "ui.h"

#define FB_W 800
#define FB_H 480

static void dump_ppm(const char *path, const uint16_t *fb)
{
    FILE *f = fopen(path, "wb");
    int i;

    if (f == NULL) {
        printf("  cannot open %s\n", path);
        return;
    }
    (void)fprintf(f, "P6\n%d %d\n255\n", FB_W, FB_H);
    for (i = 0; i < FB_W * FB_H; i++) {
        uint16_t p = fb[i];
        uint8_t rgb[3];

        rgb[0] = (uint8_t)(((p >> 11) & 0x1FU) << 3);
        rgb[1] = (uint8_t)(((p >> 5) & 0x3FU) << 2);
        rgb[2] = (uint8_t)((p & 0x1FU) << 3);
        (void)fwrite(rgb, 1, 3, f);
    }
    (void)fclose(f);
}

void test_ui(void)
{
    static uint16_t fb[FB_W * FB_H];
    ui_model_t m;
    app_config_t cfg;
    int page;

    memset(&m, 0, sizeof(m));
    app_config_defaults(&cfg);
    cfg.brightness = 80U;
    cfg.gps_timeout_s = 5U;
    cfg.log_interval_s = 1U;

    m.state = APP_RECORDING;
    m.gps_state = GPS_ST_VALID;
    m.speed_kmh_x100 = 2340U;
    m.avg_speed_kmh_x100 = 1845U;
    m.max_speed_kmh_x100 = 3870U;
    m.avg_pace_s = 195U;
    m.distance_m = 12345U;
    m.active_s = 3661U;
    m.utc = 1784116800U;
    m.utc_valid = true;
    m.temp_x10 = 236;
    m.humidity = 54U;
    m.light_pct = 67U;
    m.env_valid = true;
    m.pitch_x10 = 125;
    m.roll_x10 = -342;
    m.mpu_ok = true;
    m.crash_count = 1U;
    m.flash_ok = true;
    m.cfg = &cfg;
    m.trip_count = 2U;
    m.trips[0].start_utc = 1784116800U;
    m.trips[0].distance_m = 12345U;
    m.trips[0].moving_s = 3661U;
    m.trips[0].points = 512U;
    m.trips[0].flags = TRIP_INFO_FLAG_SUMMARY;
    m.trips[1].start_utc = 1784030400U;
    m.trips[1].distance_m = 4120U;
    m.trips[1].moving_s = 1200U;
    m.trips[1].points = 180U;
    m.trips[1].flags = TRIP_INFO_FLAG_SUMMARY;

    /* synthetic loop track */
    {
        int i;

        m.track_count = 80U;
        for (i = 0; i < 80; i++) {
            double a = (double)i * 6.2831853 / 80.0;

            m.track_lat[i] = 312057600 + (int32_t)(sin(a) * 9000.0);
            m.track_lon[i] = 1213909450 + (int32_t)(cos(a) * 12000.0);
        }
    }

    for (page = 0; page < (int)UI_PAGE_COUNT; page++) {
        char path[64];

        m.page = (uint8_t)page;
        m.menu_index = 2U;
        ui_render(&m, fb, FB_W, FB_H);
        (void)snprintf(path, sizeof(path), "..\\out\\page%u.ppm", (unsigned)page);
        dump_ppm(path, fb);
        /* header painted, and the page is not a flat colour */
        CHECK_EQ_I(fb[0], COL_PANEL);
        {
            uint16_t seen[32];
            int distinct = 0;
            int i;

            for (i = 0; i < FB_W * FB_H; i += 97) {
                int j;
                bool found = false;

                for (j = 0; j < distinct; j++) {
                    if (seen[j] == fb[i]) {
                        found = true;
                        break;
                    }
                }
                if (!found && (distinct < 32)) {
                    seen[distinct++] = fb[i];
                }
            }
            CHECK(distinct >= 6);
        }
    }

    /* crash overlay replaces the middle of the page */
    m.page = UI_PAGE_DASHBOARD;
    m.crash_pending = true;
    m.crash_peak_g_x10 = 34U;
    ui_render(&m, fb, FB_W, FB_H);
    dump_ppm("..\\out\\page_crash.ppm", fb);
    CHECK(fb[240 * FB_W + 400] == COL_PANEL);

    /* toast */
    m.crash_pending = false;
    (void)snprintf(m.toast, sizeof(m.toast), "已保存");
    m.now_ms = 1000U;
    m.toast_until_ms = 3000U;
    ui_render(&m, fb, FB_W, FB_H);
    dump_ppm("..\\out\\page_toast.ppm", fb);
    CHECK(fb[430 * FB_W + 400] != COL_BG);
}
