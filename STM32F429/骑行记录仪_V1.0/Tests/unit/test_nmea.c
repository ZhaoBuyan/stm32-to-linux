#include "test_util.h"

#include "nmea.h"

static const char *k_std =
    "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";
static const char *k_gn =
    "$GNRMC,001031.00,A,3112.3456,N,12123.4567,E,12.34,180.0,010125,,,A*4F";
static const char *k_south =
    "$GPRMC,081836,A,3751.65,S,14507.36,E,000.0,360.0,130998,011.3,E*62";
static const char *k_void =
    "$GNRMC,235959.00,V,,,,,,,010125,,,N*65";
static const char *k_gga =
    "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
static const char *k_west =
    "$GPRMC,120000.00,A,3959.9999,S,11620.0001,W,25.00,090.0,150726,,,A*58";
static const char *k_slow =
    "$GPRMC,120000.00,A,3112.3456,N,12123.4567,E,0.0,,150726,,,A*72";
static const char *k_nodate =
    "$GPRMC,120000.00,A,3112.3456,N,12123.4567,E,5.0,90.0,,,,,*0A";
static const char *k_badlat =
    "$GPRMC,120000.00,A,9500.0000,N,12123.4567,E,5.0,90.0,150726,,,A*69";

void test_nmea(void)
{
    gps_fix_t fix;
    nmea_parser_t p;

    /* ---- standard sentence ---- */
    memset(&fix, 0, sizeof(fix));
    CHECK_EQ_I(nmea_parse_line(k_std, &fix), NMEA_OK);
    CHECK(fix.valid);
    CHECK_NEAR(fix.lat_e7 / 1e7, 48.11730, 1e-5);
    CHECK_NEAR(fix.lon_e7 / 1e7, 11.5166667, 1e-5);
    CHECK_EQ_I(fix.speed_kmh_x100, 4148);
    CHECK_EQ_I(fix.utc, 764426119U);

    /* ---- GN talker, 2025 date, mode A ---- */
    memset(&fix, 0, sizeof(fix));
    CHECK_EQ_I(nmea_parse_line(k_gn, &fix), NMEA_OK);
    CHECK(fix.valid);
    CHECK_NEAR(fix.lat_e7 / 1e7, 31.2057600, 1e-6);
    CHECK_NEAR(fix.lon_e7 / 1e7, 121.3909450, 1e-6);
    CHECK_EQ_I(fix.speed_kmh_x100, 2285);
    CHECK_EQ_I(fix.utc, 1735690231U);
    CHECK_EQ_I(fix.mode, GPS_MODE_AUTONOMOUS);

    /* ---- southern / western hemispheres ---- */
    memset(&fix, 0, sizeof(fix));
    CHECK_EQ_I(nmea_parse_line(k_west, &fix), NMEA_OK);
    CHECK_NEAR(fix.lat_e7 / 1e7, -39.9999983, 1e-5);
    CHECK_NEAR(fix.lon_e7 / 1e7, -116.3333350, 1e-5);
    CHECK_EQ_I(fix.speed_kmh_x100, 4630);
    CHECK_EQ_I(fix.utc, 1784116800U);

    /* ---- status V: not usable, but timestamp still decoded ---- */
    memset(&fix, 0, sizeof(fix));
    fix.lat_e7 = 12345;
    CHECK_EQ_I(nmea_parse_line(k_void, &fix), NMEA_OK);
    CHECK(!fix.valid);
    CHECK_EQ_I(fix.lat_e7, 0);
    CHECK_EQ_I(fix.utc, 1735775999U);

    /* ---- no fix yet: RMC with empty time must be accepted, utc = 0 ---- */
    memset(&fix, 0, sizeof(fix));
    CHECK_EQ_I(nmea_parse_line("$GPRMC,,V,,,,,,,,,,N*53", &fix), NMEA_OK);
    CHECK(!fix.valid);
    CHECK_EQ_I(fix.utc, 0);

    /* ---- other sentence types are valid but not RMC ---- */
    CHECK_EQ_I(nmea_parse_line(k_gga, &fix), NMEA_NOT_RMC);

    /* ---- zero speed, empty course ---- */
    CHECK_EQ_I(nmea_parse_line(k_slow, &fix), NMEA_OK);
    CHECK(fix.valid);
    CHECK_EQ_I(fix.speed_kmh_x100, 0);
    CHECK_EQ_I(fix.course_x10, 0);

    /* ---- missing date: no absolute timestamp ---- */
    CHECK_EQ_I(nmea_parse_line(k_nodate, &fix), NMEA_OK);
    CHECK_EQ_I(fix.utc, 0);

    /* ---- impossible latitude ---- */
    CHECK_EQ_I(nmea_parse_line(k_badlat, &fix), NMEA_BAD_FORMAT);

    /* ---- checksum errors ---- */
    {
        char broken[128];

        strcpy(broken, k_std);
        broken[strlen(broken) - 1] = 'B'; /* corrupt the checksum */
        CHECK_EQ_I(nmea_parse_line(broken, &fix), NMEA_BAD_CHECKSUM);

        CHECK_EQ_I(nmea_parse_line("$GPRMC,123519,A*7F", &fix), NMEA_BAD_CHECKSUM);
        CHECK_EQ_I(nmea_parse_line("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W", &fix),
                   NMEA_BAD_FORMAT); /* no checksum at all */
        CHECK_EQ_I(nmea_parse_line("GPRMC,123519,A*00", &fix), NMEA_BAD_FORMAT);
    }

    /* ---- streaming: split into bytes, mixed line endings ---- */
    nmea_init(&p);
    {
        const char *s = k_gn;
        nmea_event_t ev = NMEA_EV_NONE;
        size_t i;

        for (i = 0U; i < strlen(s); i++) {
            ev = nmea_feed(&p, (uint8_t)s[i], &fix, 5000U);
        }
        ev = nmea_feed(&p, (uint8_t)'\r', &fix, 5000U);
        ev = nmea_feed(&p, (uint8_t)'\n', &fix, 5000U);
        CHECK_EQ_I(ev, NMEA_EV_RMC);
        CHECK_EQ_I(fix.tick_ms, 5000U);
        CHECK_EQ_I(fix.utc, 1735690231U);
    }
    CHECK_EQ_I(p.sentences, 1);
    CHECK_EQ_I(p.rmc_ok, 1);

    /* ---- two concatenated sentences ---- */
    nmea_init(&p);
    {
        const char *s = k_std;
        nmea_event_t ev = NMEA_EV_NONE;
        size_t i;

        for (i = 0U; i < strlen(s); i++) {
            ev = nmea_feed(&p, (uint8_t)s[i], &fix, 1U);
        }
        ev = nmea_feed(&p, (uint8_t)'\n', &fix, 1U);
        CHECK_EQ_I(ev, NMEA_EV_RMC);
        for (i = 0U; i < strlen(k_gga); i++) {
            ev = nmea_feed(&p, (uint8_t)k_gga[i], &fix, 1U);
        }
        ev = nmea_feed(&p, (uint8_t)'\n', &fix, 1U);
        CHECK_EQ_I(ev, NMEA_EV_SENTENCE);
    }
    CHECK_EQ_I(p.sentences, 2);
    CHECK_EQ_I(p.rmc_ok, 1);

    /* ---- overflowed line recovers on the next '$' ---- */
    nmea_init(&p);
    {
        int i;
        nmea_event_t ev = NMEA_EV_NONE;

        ev = nmea_feed(&p, (uint8_t)'$', &fix, 0U);
        CHECK_EQ_I(ev, NMEA_EV_NONE);
        for (i = 0; i < 300; i++) {
            ev = nmea_feed(&p, (uint8_t)'A', &fix, 0U);
        }
        CHECK_EQ_I(ev, NMEA_EV_NONE);
        ev = nmea_feed(&p, (uint8_t)'\n', &fix, 0U);
        CHECK_EQ_I(ev, NMEA_EV_OVERFLOW);
        CHECK_EQ_I(p.overflow, 1);
    }
    {
        const char *s = k_gn;
        nmea_event_t ev = NMEA_EV_NONE;
        size_t i;

        for (i = 0U; i < strlen(s); i++) {
            ev = nmea_feed(&p, (uint8_t)s[i], &fix, 2U);
        }
        ev = nmea_feed(&p, (uint8_t)'\n', &fix, 2U);
        CHECK_EQ_I(ev, NMEA_EV_RMC);
    }

    /* ---- corrupted checksum is counted, not fatal ---- */
    nmea_init(&p);
    {
        char broken[128];
        size_t i;

        strcpy(broken, k_std);
        broken[strlen(broken) - 1] = '0';
        for (i = 0U; i < strlen(broken); i++) {
            (void)nmea_feed(&p, (uint8_t)broken[i], &fix, 0U);
        }
        CHECK_EQ_I(nmea_feed(&p, (uint8_t)'\n', &fix, 0U), NMEA_EV_BAD_CHECKSUM);
        CHECK_EQ_I(p.bad_checksum, 1);
        CHECK_EQ_I(p.rmc_ok, 0);
    }
}
