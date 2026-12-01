#include "test_util.h"

#include <math.h>

#include "crash_detect.h"
#include "dht11.h"
#include "ec11.h"
#include "fake_platform.h"
#include "light.h"
#include "mpu6050.h"

static void set_encoder(fake_plat_t *fp, int a, int b)
{
    fp->pins[PIN_EC11_A] = (a != 0);
    fp->pins[PIN_EC11_B] = (b != 0);
}

static void step_encoder(fake_plat_t *fp, ec11_t *e, int a, int b, uint32_t *now)
{
    set_encoder(fp, a, b);
    *now += 5U;
    (void)ec11_poll(e, *now);
}

void test_sensors(void)
{
    fake_plat_t fp;
    const platform_t *plat;

    fake_plat_init(&fp);
    plat = fake_plat_if(&fp);
    fake_set_accel_g(&fp, 0.0, 0.0, 1.0);

    /* ---------------- EC11 quadrature ---------------- */
    {
        ec11_t e;
        uint32_t now = 1000U;
        int events = 0;
        int i;

        fp.pins[PIN_EC11_A] = true;
        fp.pins[PIN_EC11_B] = true;
        fp.pins[PIN_EC11_SW] = true;
        ec11_init(&e, plat);

        /* one full clockwise cycle = 4 valid transitions = one detent */
        for (i = 0; i < 4; i++) {
            static const int seq[4][2] = {{0, 1}, {0, 0}, {1, 0}, {1, 1}};

            now += 5U;
            if (ec11_poll(&e, now) == EC11_EV_CW) {
                events++;
            }
            set_encoder(&fp, seq[i][0], seq[i][1]);
        }
        now += 5U;
        if (ec11_poll(&e, now) == EC11_EV_CW) {
            events++;
        }
        CHECK_EQ_I(events, 1);

        /* counter clockwise */
        events = 0;
        for (i = 0; i < 4; i++) {
            static const int seq[4][2] = {{1, 0}, {0, 0}, {0, 1}, {1, 1}};

            now += 5U;
            if (ec11_poll(&e, now) == EC11_EV_CCW) {
                events++;
            }
            set_encoder(&fp, seq[i][0], seq[i][1]);
        }
        now += 5U;
        if (ec11_poll(&e, now) == EC11_EV_CCW) {
            events++;
        }
        CHECK_EQ_I(events, 1);

        /* contact bounce faster than the 3 ms debounce is ignored */
        {
            uint32_t before = e.bounce_events;

            set_encoder(&fp, 0, 1);
            (void)ec11_poll(&e, now + 1U);
            set_encoder(&fp, 1, 1);
            (void)ec11_poll(&e, now + 2U);
            CHECK(e.bounce_events > before);
        }

        /* button: short press and long press */
        set_encoder(&fp, 1, 1);
        fp.pins[PIN_EC11_SW] = false;
        now += 5U;
        (void)ec11_poll(&e, now);
        now += 30U;
        (void)ec11_poll(&e, now);
        fp.pins[PIN_EC11_SW] = true;
        now += 30U;
        CHECK_EQ_I(ec11_poll(&e, now), EC11_EV_PRESS);

        fp.pins[PIN_EC11_SW] = false;
        now += 30U;
        (void)ec11_poll(&e, now);
        now += 1300U;
        CHECK_EQ_I(ec11_poll(&e, now), EC11_EV_LONG);
        now += 100U;
        CHECK_EQ_I(ec11_poll(&e, now), EC11_EV_NONE);
        fp.pins[PIN_EC11_SW] = true;
    }

    /* ---------------- DHT11 ---------------- */
    {
        uint8_t good[5] = {45U, 0U, 23U, 5U, 73U};
        uint8_t bad[5] = {45U, 0U, 23U, 5U, 72U};
        uint8_t range[5] = {101U, 0U, 23U, 5U, 129U};
        int16_t temp = 0;
        uint8_t humi = 0;

        CHECK(dht11_decode(good, &temp, &humi));
        CHECK_EQ_I(temp, 235);
        CHECK_EQ_I(humi, 45);
        CHECK(!dht11_decode(bad, &temp, &humi));
        CHECK(!dht11_decode(range, &temp, &humi));
        CHECK(!dht11_decode(good, NULL, &humi));
    }

    /* ---------------- light ---------------- */
    {
        light_t l;

        light_init(&l, plat, 0U);
        CHECK(l.use_als);
        CHECK(light_read(&l));
        CHECK_EQ_I(l.percent, 100);
        CHECK_EQ_I(l.level, 4);

        light_from_raw(&l, 0U);
        CHECK_EQ_I(l.percent, 0);
        CHECK_EQ_I(l.level, 0);
        light_from_raw(&l, 4095U);
        CHECK_EQ_I(l.percent, 100);
        CHECK_EQ_I(l.level, 4);
        light_from_raw(&l, 2048U);
        CHECK_EQ_I(l.percent, 50);
        CHECK_EQ_I(l.level, 2);

        fp.adc_raw = 3000U;
        fp.als_ack = false; /* sensor lost: driver must fall back to the ADC */
        CHECK(light_read(&l));
        CHECK(!l.use_als);
        CHECK_EQ_I(l.percent, 73);
    }

    /* ---------------- crash detection ---------------- */
    {
        crash_detect_t cd;
        motion_sample_t s;
        uint16_t peak = 0U;
        int i;

        crash_detect_init(&cd, 2U);
        memset(&s, 0, sizeof(s));
        s.magnitude_mg = 1200U;
        CHECK(!crash_detect_update(&cd, &s, 1000U, NULL));

        s.magnitude_mg = 2500U;
        CHECK(!crash_detect_update(&cd, &s, 1020U, &peak));
        CHECK(crash_detect_update(&cd, &s, 1040U, &peak));
        CHECK_EQ_I(peak, 25); /* 2.5 g */
        CHECK(crash_detect_is_candidate(&cd));
        CHECK_EQ_I(cd.candidates, 1);

        /* already pending: no new candidate */
        CHECK(!crash_detect_update(&cd, &s, 1100U, &peak));
        crash_detect_clear(&cd);
        s.magnitude_mg = 5000U;
        for (i = 0; i < 4; i++) {
            (void)crash_detect_update(&cd, &s, 2000U + (uint32_t)i * 20U, &peak);
        }
        CHECK(!crash_detect_is_candidate(&cd)); /* refractory window */
    }

    /* ---------------- MPU6050 ---------------- */
    {
        mpu6050_t m;
        motion_sample_t s;

        fake_set_accel_g(&fp, 0.0, 0.0, 1.0);
        fake_set_gyro_dps(&fp, 0.0, 0.0, 0.0);
        CHECK(mpu6050_begin(&m, plat, MPU6050_ADDR_DEFAULT));
        CHECK(mpu6050_present(&m));
        CHECK(mpu6050_read(&m, &s, 2000U));
        CHECK_NEAR(s.magnitude_mg, 1000.0, 30.0);
        CHECK_NEAR(s.az_mg, 1000.0, 30.0);

        fp.mpu_ack = false;
        CHECK(!mpu6050_read(&m, &s, 2100U));
        CHECK(!mpu6050_present(&m));
    }
}
