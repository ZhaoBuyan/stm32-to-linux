#include "test_util.h"

#include "util_time.h"

static uint32_t epoch_of(uint16_t y, uint8_t mo, uint8_t d, uint8_t h, uint8_t mi, uint8_t s)
{
    utc_time_t t;

    t.year = y;
    t.month = mo;
    t.day = d;
    t.hour = h;
    t.minute = mi;
    t.second = s;
    return time_utc_to_epoch(&t);
}

void test_time(void)
{
    utc_time_t t;
    char buf[32];

    CHECK_EQ_I(epoch_of(1970, 1, 1, 0, 0, 0), 0);
    CHECK_EQ_I(epoch_of(2000, 1, 1, 0, 0, 0), 946684800);
    CHECK_EQ_I(epoch_of(2025, 1, 1, 0, 0, 0), 1735689600);
    CHECK_EQ_I(epoch_of(2024, 2, 29, 0, 0, 0), 1709164800);

    CHECK_EQ_I(epoch_of(2023, 2, 29, 0, 0, 0), 0);
    CHECK_EQ_I(epoch_of(2026, 13, 1, 0, 0, 0), 0);
    CHECK_EQ_I(epoch_of(2026, 1, 1, 24, 0, 0), 0);
    CHECK(!time_date_is_valid(2026, 4, 31));
    CHECK(time_date_is_valid(2000, 2, 29));

    time_epoch_to_utc(1735689600U, &t);
    CHECK_EQ_I(t.year, 2025);
    CHECK_EQ_I(t.month, 1);
    CHECK_EQ_I(t.day, 1);
    CHECK_EQ_I(t.hour, 0);

    time_epoch_to_utc(1709164800U, &t);
    CHECK_EQ_I(t.year, 2024);
    CHECK_EQ_I(t.month, 2);
    CHECK_EQ_I(t.day, 29);

    /* round trip over ~50 years */
    {
        uint32_t e;

        for (e = 100000000U; e < 1800000000U; e += 7777777U) {
            utc_time_t a;

            time_epoch_to_utc(e, &a);
            CHECK_EQ_I(time_utc_to_epoch(&a), e);
        }
    }

    CHECK_EQ_I(time_format_hms(0U, buf, sizeof(buf)), 5);
    CHECK_STR(buf, "00:00");
    time_format_hms(3723U, buf, sizeof(buf));
    CHECK_STR(buf, "1:02:03");
    time_format_pace(300U, buf, sizeof(buf));
    CHECK_STR(buf, "5'00\"");
    time_format_pace(0U, buf, sizeof(buf));
    CHECK_STR(buf, "--'--\"");
}
