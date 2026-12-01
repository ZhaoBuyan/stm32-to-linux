#include "util_time.h"

#include <stdio.h>

int64_t time_days_from_civil(int32_t y, uint32_t m, uint32_t d)
{
    int32_t  y2;
    int32_t  era;
    uint32_t yoe;
    uint32_t doy;
    uint32_t doe;
    int32_t  mp;

    y2 = y - ((m <= 2U) ? 1 : 0);
    era = (y2 >= 0 ? y2 : y2 - 399) / 400;
    yoe = (uint32_t)(y2 - era * 400);                    /* [0, 399] */
    mp = (int32_t)m + ((m > 2U) ? -3 : 9);               /* [0, 11] */
    doy = (uint32_t)((153 * mp + 2) / 5) + d - 1U;       /* [0, 365] */
    doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;      /* [0, 146096] */
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

void time_civil_from_days(int64_t z, int32_t *y, uint32_t *m, uint32_t *d)
{
    int64_t  era;
    uint32_t doe;
    uint32_t yoe;
    int32_t  yy;
    uint32_t doy;
    uint32_t mp;

    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (uint32_t)(z - era * 146097);                             /* [0, 146096] */
    yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U; /* [0, 399] */
    yy = (int32_t)yoe + (int32_t)era * 400;
    doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);               /* [0, 365] */
    mp = (5U * doy + 2U) / 153U;                                    /* [0, 11] */
    *d = doy - (153U * mp + 2U) / 5U + 1U;                          /* [1, 31] */
    *m = (uint32_t)((int32_t)mp + ((mp < 10U) ? 3 : -9));           /* [1, 12] */
    *y = yy + ((*m <= 2U) ? 1 : 0);
}

bool time_date_is_valid(int32_t y, uint32_t m, uint32_t d)
{
    static const uint8_t dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint32_t max_day;
    bool leap;

    if ((y < 1970) || (y > 2200) || (m < 1U) || (m > 12U) || (d < 1U)) {
        return false;
    }
    leap = (((y % 4) == 0) && (((y % 100) != 0) || ((y % 400) == 0)));
    max_day = dim[m - 1U] + ((m == 2U && leap) ? 1U : 0U);
    return d <= max_day;
}

uint32_t time_utc_to_epoch(const utc_time_t *t)
{
    int64_t days;

    if (t == NULL) {
        return 0U;
    }
    if (!time_date_is_valid(t->year, t->month, t->day)) {
        return 0U;
    }
    if ((t->hour > 23U) || (t->minute > 59U) || (t->second > 60U)) {
        return 0U;
    }
    days = time_days_from_civil(t->year, t->month, t->day);
    if (days < 0) {
        return 0U;
    }
    return (uint32_t)(days * 86400 + (int64_t)t->hour * 3600 + (int64_t)t->minute * 60 + t->second);
}

void time_epoch_to_utc(uint32_t epoch, utc_time_t *out)
{
    int64_t days;
    uint32_t rem;
    int32_t y;
    uint32_t m;
    uint32_t d;

    if (out == NULL) {
        return;
    }
    days = (int64_t)(epoch / 86400U);
    rem = epoch % 86400U;
    time_civil_from_days(days, &y, &m, &d);
    out->year = (uint16_t)y;
    out->month = (uint8_t)m;
    out->day = (uint8_t)d;
    out->hour = (uint8_t)(rem / 3600U);
    out->minute = (uint8_t)((rem % 3600U) / 60U);
    out->second = (uint8_t)(rem % 60U);
}

int time_format_hms(uint32_t seconds, char *buf, int cap)
{
    int n;

    if ((buf == NULL) || (cap <= 0)) {
        return 0;
    }
    if (seconds >= 3600U) {
        n = snprintf(buf, (size_t)cap, "%u:%02u:%02u", (unsigned)(seconds / 3600U),
                     (unsigned)((seconds % 3600U) / 60U), (unsigned)(seconds % 60U));
    } else {
        n = snprintf(buf, (size_t)cap, "%02u:%02u", (unsigned)(seconds / 60U),
                     (unsigned)(seconds % 60U));
    }
    return n > 0 ? n : 0;
}

int time_format_pace(uint32_t sec_per_km, char *buf, int cap)
{
    int n;

    if ((buf == NULL) || (cap <= 0)) {
        return 0;
    }
    if ((sec_per_km == 0U) || (sec_per_km > 35999U)) {
        n = snprintf(buf, (size_t)cap, "--'--\"");
    } else {
        n = snprintf(buf, (size_t)cap, "%u'%02u\"", (unsigned)(sec_per_km / 60U),
                     (unsigned)(sec_per_km % 60U));
    }
    return n > 0 ? n : 0;
}
