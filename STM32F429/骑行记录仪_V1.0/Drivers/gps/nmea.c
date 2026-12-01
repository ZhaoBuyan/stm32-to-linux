#include "nmea.h"

#include <string.h>

#include "util_time.h"

/* ------------------------------------------------------------------------- */
/* small parsers                                                             */
/* ------------------------------------------------------------------------- */

static bool is_digit(char c)
{
    return (c >= '0') && (c <= '9');
}

static int hex_nibble(char c)
{
    if ((c >= '0') && (c <= '9')) {
        return c - '0';
    }
    if ((c >= 'A') && (c <= 'F')) {
        return c - 'A' + 10;
    }
    if ((c >= 'a') && (c <= 'f')) {
        return c - 'a' + 10;
    }
    return -1;
}

/** Parse an unsigned decimal with a fixed number of fraction digits.
 *  Extra fraction digits are truncated. Returns false on any invalid byte. */
static bool parse_scaled(const char *s, uint8_t frac_digits, uint64_t *out)
{
    uint64_t value = 0U;
    uint64_t scale = 1U;
    uint8_t seen_dot = 0U;
    uint8_t digits_int = 0U;
    uint8_t digits_frac = 0U;
    uint8_t i;

    if ((s == NULL) || (*s == '\0')) {
        return false;
    }
    for (i = 0U; i < frac_digits; i++) {
        scale *= 10U;
    }
    for (i = 0U; s[i] != '\0'; i++) {
        char c = s[i];

        if (c == '.') {
            if (seen_dot != 0U) {
                return false;
            }
            seen_dot = 1U;
            continue;
        }
        if (!is_digit(c)) {
            return false;
        }
        if (seen_dot == 0U) {
            if (digits_int >= 9U) {
                return false;
            }
            value = value * 10U + (uint64_t)(c - '0');
            digits_int++;
        } else if (digits_frac < frac_digits) {
            value = value * 10U + (uint64_t)(c - '0');
            digits_frac++;
        }
    }
    if ((digits_int == 0U) && (digits_frac == 0U)) {
        return false;
    }
    while (digits_frac < frac_digits) {
        value *= 10U;
        digits_frac++;
    }
    *out = value;
    (void)scale;
    return true;
}

/** ddmm.mmmm / dddmm.mmmm -> degrees * 1e7. */
static bool parse_coord(const char *s, bool is_lat, int32_t *out)
{
    uint64_t scaled;
    uint32_t deg;
    uint32_t min_scaled;
    int64_t e7;

    if (!parse_scaled(s, 6U, &scaled)) {
        return false;
    }
    deg = (uint32_t)(scaled / 100000000U);
    min_scaled = (uint32_t)(scaled % 100000000U);
    if (min_scaled >= 60000000U) {
        return false;
    }
    if (deg > (is_lat ? 90U : 180U)) {
        return false;
    }
    e7 = (int64_t)deg * 10000000 + (int64_t)((min_scaled + 3U) / 6U);
    *out = (int32_t)e7;
    return true;
}

/** hhmmss[.sss] -> h/m/s. */
static bool parse_utc_time(const char *s, utc_time_t *t)
{
    uint32_t v;

    if ((s == NULL) || (strlen(s) < 6U)) {
        return false;
    }
    if (!is_digit(s[0]) || !is_digit(s[1]) || !is_digit(s[2]) ||
        !is_digit(s[3]) || !is_digit(s[4]) || !is_digit(s[5])) {
        return false;
    }
    v = (uint32_t)(s[0] - '0') * 10U + (uint32_t)(s[1] - '0');
    t->hour = (uint8_t)v;
    t->minute = (uint8_t)((uint32_t)(s[2] - '0') * 10U + (uint32_t)(s[3] - '0'));
    t->second = (uint8_t)((uint32_t)(s[4] - '0') * 10U + (uint32_t)(s[5] - '0'));
    if ((s[6] != '\0') && (s[6] != '.')) {
        return false;
    }
    return (t->hour <= 23U) && (t->minute <= 59U) && (t->second <= 60U);
}

/** ddmmyy -> full date (00..79 => 2000..2079). */
static bool parse_utc_date(const char *s, utc_time_t *t)
{
    uint32_t yy;
    uint32_t mm;
    uint32_t dd;
    uint8_t i;

    if ((s == NULL) || (strlen(s) != 6U)) {
        return false;
    }
    for (i = 0U; i < 6U; i++) {
        if (!is_digit(s[i])) {
            return false;
        }
    }
    dd = (uint32_t)(s[0] - '0') * 10U + (uint32_t)(s[1] - '0');
    mm = (uint32_t)(s[2] - '0') * 10U + (uint32_t)(s[3] - '0');
    yy = (uint32_t)(s[4] - '0') * 10U + (uint32_t)(s[5] - '0');
    t->year = (uint16_t)((yy <= 79U) ? (2000U + yy) : (1900U + yy));
    t->month = (uint8_t)mm;
    t->day = (uint8_t)dd;
    return time_date_is_valid((int32_t)t->year, mm, dd);
}

static int split_fields(char *body, char **fields, int max_fields)
{
    int count = 0;
    char *p = body;

    fields[count++] = p;
    while (*p != '\0') {
        if (*p == ',') {
            *p = '\0';
            if (count >= max_fields) {
                return -1;
            }
            fields[count++] = p + 1;
        }
        p++;
    }
    return count;
}

uint8_t nmea_checksum(const char *body, uint8_t len)
{
    uint8_t x = 0U;
    uint8_t i;

    for (i = 0U; i < len; i++) {
        x ^= (uint8_t)body[i];
    }
    return x;
}

const char *nmea_version(void)
{
    return "nmea 1.0";
}

/* ------------------------------------------------------------------------- */
/* RMC                                                                       */
/* ------------------------------------------------------------------------- */

static nmea_result_t parse_rmc(char **f, int nfields, gps_fix_t *out)
{
    utc_time_t t;
    uint32_t utc = 0U;
    uint16_t speed_kmh_x100 = 0U;
    uint16_t course_x10 = 0U;
    int32_t lat = 0;
    int32_t lon = 0;
    bool valid = false;

    if (nfields < 10) {
        return NMEA_BAD_FORMAT;
    }
    /* f[0] = talker+RMC, f[1] = time, f[2] = status, f[3..6] = position */
    if ((f[2][0] == 'A') || (f[2][0] == 'a')) {
        if (f[2][1] != '\0') {
            return NMEA_BAD_FORMAT;
        }
        valid = true;
    } else if ((f[2][0] == 'V') || (f[2][0] == 'v')) {
        if (f[2][1] != '\0') {
            return NMEA_BAD_FORMAT;
        }
        valid = false;
    } else {
        return NMEA_BAD_FORMAT;
    }

    {
        bool have_time = parse_utc_time(f[1], &t);

        /* Before the first fix some receivers emit an RMC with an empty time
         * field and status V. That is a valid "no fix yet" report, not a
         * malformed sentence: accept it with utc = 0. */
        if (!have_time && valid) {
            return NMEA_BAD_FORMAT;
        }
        if (have_time && parse_utc_date(f[9], &t)) {
            utc = time_utc_to_epoch(&t);
        }
    }
    if (valid) {
        int32_t tmp;

        if (!parse_coord(f[3], true, &tmp)) {
            return NMEA_BAD_FORMAT;
        }
        if ((f[4][0] == 'S') || (f[4][0] == 's')) {
            tmp = -tmp;
        } else if ((f[4][0] != 'N') && (f[4][0] != 'n')) {
            return NMEA_BAD_FORMAT;
        }
        lat = tmp;

        if (!parse_coord(f[5], false, &tmp)) {
            return NMEA_BAD_FORMAT;
        }
        if ((f[6][0] == 'W') || (f[6][0] == 'w')) {
            tmp = -tmp;
        } else if ((f[6][0] != 'E') && (f[6][0] != 'e')) {
            return NMEA_BAD_FORMAT;
        }
        lon = tmp;

        if (f[7][0] != '\0') {
            uint64_t kn_x100;

            if (!parse_scaled(f[7], 2U, &kn_x100)) {
                return NMEA_BAD_FORMAT;
            }
            if (kn_x100 > 200000U) { /* > 2000 kn: nonsense */
                return NMEA_BAD_FORMAT;
            }
            speed_kmh_x100 = (uint16_t)(((kn_x100 * 1852U) + 500U) / 1000U);
        }
        if (f[8][0] != '\0') {
            uint64_t crs_x10;

            if (!parse_scaled(f[8], 1U, &crs_x10)) {
                return NMEA_BAD_FORMAT;
            }
            if (crs_x10 >= 3600U) {
                return NMEA_BAD_FORMAT;
            }
            course_x10 = (uint16_t)crs_x10;
        }
    }

    out->valid = valid;
    out->lat_e7 = lat;
    out->lon_e7 = lon;
    out->speed_kmh_x100 = speed_kmh_x100;
    out->course_x10 = course_x10;
    out->utc = utc;
    out->tick_ms = 0U;
    out->mode = GPS_MODE_UNKNOWN;
    if (nfields > 12 && f[12][0] != '\0') {
        switch (f[12][0]) {
        case 'A': out->mode = GPS_MODE_AUTONOMOUS; break;
        case 'D': out->mode = GPS_MODE_DGPS; break;
        case 'E': out->mode = GPS_MODE_ESTIMATED; break;
        case 'M': out->mode = GPS_MODE_MANUAL; break;
        case 'S': out->mode = GPS_MODE_SIMULATED; break;
        default:  out->mode = GPS_MODE_UNKNOWN; break;
        }
    }
    return NMEA_OK;
}

nmea_result_t nmea_parse_line(const char *line, gps_fix_t *out)
{
    char body[NMEA_LINE_MAX];
    const char *star;
    const char *p;
    uint8_t body_len;
    uint8_t sum;
    int hi;
    int lo;
    size_t total;

    if ((line == NULL) || (out == NULL)) {
        return NMEA_BAD_FORMAT;
    }
    total = strlen(line);
    while ((total > 0U) && ((line[total - 1U] == '\r') || (line[total - 1U] == '\n'))) {
        total--;
    }
    if ((total < 8U) || (line[0] != '$')) {
        return NMEA_BAD_FORMAT;
    }
    star = memchr(line, '*', total);
    if (star == NULL) {
        return NMEA_BAD_FORMAT;
    }
    body_len = (uint8_t)(star - (line + 1));
    if (body_len == 0U) {
        return NMEA_BAD_FORMAT;
    }
    if ((size_t)(star - line) + 2U >= total) { /* need two hex digits */
        return NMEA_BAD_FORMAT;
    }
    hi = hex_nibble(star[1]);
    lo = hex_nibble(star[2]);
    if ((hi < 0) || (lo < 0)) {
        return NMEA_BAD_FORMAT;
    }
    sum = (uint8_t)((hi << 4) | lo);
    if (sum != nmea_checksum(line + 1, body_len)) {
        return NMEA_BAD_CHECKSUM;
    }
    memcpy(body, line + 1, body_len);
    body[body_len] = '\0';

    p = body;
    /* Sentence formatter is talker(2) + "RMC" at the start of the body. */
    if ((body_len < 5U) || (memcmp(p + 2, "RMC", 3U) != 0)) {
        return NMEA_NOT_RMC;
    }
    {
        char *fields[NMEA_FIELD_MAX];
        int n = split_fields(body, fields, (int)NMEA_FIELD_MAX);

        if (n < 0) {
            return NMEA_BAD_FORMAT;
        }
        return parse_rmc(fields, n, out);
    }
}

/* ------------------------------------------------------------------------- */
/* streaming feeder                                                          */
/* ------------------------------------------------------------------------- */

void nmea_init(nmea_parser_t *p)
{
    memset(p, 0, sizeof(*p));
}

nmea_event_t nmea_feed(nmea_parser_t *p, uint8_t byte, gps_fix_t *out, uint32_t now_ms)
{
    nmea_result_t r;

    if (byte == (uint8_t)'$') {
        p->active = true;
        p->overflowed = false;
        p->len = 0U;
        p->line[p->len++] = '$';
        return NMEA_EV_NONE;
    }
    if (!p->active) {
        return NMEA_EV_NONE;
    }
    if (byte == (uint8_t)'\r') {
        return NMEA_EV_NONE;
    }
    if (byte == (uint8_t)'\n') {
        p->active = false;
        p->line[p->len] = '\0';
        if (p->overflowed) {
            p->overflow++;
            return NMEA_EV_OVERFLOW;
        }
        p->sentences++;
        r = nmea_parse_line(p->line, out);
        switch (r) {
        case NMEA_OK:
            p->rmc_ok++;
            out->tick_ms = now_ms;
            return NMEA_EV_RMC;
        case NMEA_NOT_RMC:
            return NMEA_EV_SENTENCE;
        case NMEA_BAD_CHECKSUM:
            p->bad_checksum++;
            return NMEA_EV_BAD_CHECKSUM;
        case NMEA_BAD_FORMAT:
        default:
            p->bad_format++;
            return NMEA_EV_BAD_FORMAT;
        }
    }
    if (p->len >= (NMEA_LINE_MAX - 1U)) {
        p->overflowed = true;
        return NMEA_EV_NONE;
    }
    p->line[p->len++] = (char)byte;
    return NMEA_EV_NONE;
}
