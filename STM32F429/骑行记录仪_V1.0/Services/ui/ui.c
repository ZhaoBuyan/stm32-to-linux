#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "util_time.h"

static const font_pair_t k_font = {&font_ascii16, &font_16};
static const font_pair_t k_big = {&font_digits32, &font_16};

/* ------------------------------------------------------------------------- */
/* formatting helpers                                                        */
/* ------------------------------------------------------------------------- */

static void fmt_speed(char *buf, size_t cap, uint16_t kmh_x100, bool valid)
{
    if (!valid || (kmh_x100 == 0U)) {
        (void)snprintf(buf, cap, "%s", valid ? "0.0" : "--.-");
        return;
    }
    (void)snprintf(buf, cap, "%u.%u", (unsigned)(kmh_x100 / 100U),
                   (unsigned)((kmh_x100 % 100U) / 10U));
}

static void fmt_distance(char *buf, size_t cap, uint32_t metres)
{
    if (metres < 1000U) {
        (void)snprintf(buf, cap, "%u m", (unsigned)metres);
    } else if (metres < 100000U) {
        (void)snprintf(buf, cap, "%u.%02u km", (unsigned)(metres / 1000U),
                       (unsigned)((metres % 1000U) / 10U));
    } else {
        (void)snprintf(buf, cap, "%u km", (unsigned)(metres / 1000U));
    }
}

static void fmt_clock(char *buf, size_t cap, uint32_t utc, bool valid)
{
    utc_time_t t;

    if (!valid || (utc == 0U)) {
        (void)snprintf(buf, cap, "--:--:--");
        return;
    }
    time_epoch_to_utc(utc, &t);
    (void)snprintf(buf, cap, "%02u:%02u:%02u", (unsigned)t.hour, (unsigned)t.minute,
                   (unsigned)t.second);
}

static void fmt_date(char *buf, size_t cap, uint32_t utc)
{
    utc_time_t t;

    if (utc == 0U) {
        (void)snprintf(buf, cap, "----/--/--");
        return;
    }
    time_epoch_to_utc(utc, &t);
    (void)snprintf(buf, cap, "%04u-%02u-%02u", (unsigned)t.year, (unsigned)t.month,
                   (unsigned)t.day);
}

static uint16_t unit_speed(uint16_t kmh_x100, uint8_t unit)
{
    if (unit == 1U) { /* mph */
        return (uint16_t)(((uint32_t)kmh_x100 * 621U) / 1000U);
    }
    return kmh_x100;
}

const char *ui_state_text(app_state_t st)
{
    switch (st) {
    case APP_BOOT_SELFTEST: return "\350\207\252\346\243\200";
    case APP_READY:         return "\345\260\261\347\273\252";
    case APP_RECORDING:     return "\350\256\260\345\275\225\344\270\255";
    case APP_PAUSED:        return "\345\267\262\346\232\202\345\201\234";
    case APP_FINISHING:     return "\345\256\214\346\210\220";
    case APP_FAULT:         return "\346\225\205\351\232\234";
    default:                return "?";
    }
}

const char *ui_gps_text(gps_state_t st)
{
    switch (st) {
    case GPS_ST_NO_DATA:    return "\347\255\211\345\276\205\345\256\232\344\275\215";
    case GPS_ST_INVALID:    return "\346\234\252\345\256\232\344\275\215";
    case GPS_ST_VALID:      return "\345\267\262\345\256\232\344\275\215";
    case GPS_ST_STALE:      return "\350\277\207\346\234\237";
    default:                return "?";
    }
}

static uint16_t state_color(app_state_t st)
{
    switch (st) {
    case APP_RECORDING: return COL_GREEN;
    case APP_PAUSED:    return COL_AMBER;
    case APP_FAULT:     return COL_RED;
    case APP_FINISHING: return COL_ACCENT;
    default:            return COL_DIM;
    }
}

static uint16_t gps_color(gps_state_t st)
{
    switch (st) {
    case GPS_ST_VALID:   return COL_GREEN;
    case GPS_ST_STALE:   return COL_AMBER;
    case GPS_ST_INVALID: return COL_RED;
    default:             return COL_DIM;
    }
}

/* ------------------------------------------------------------------------- */
/* pages                                                                     */
/* ------------------------------------------------------------------------- */

static void draw_header(gfx_canvas_t *c, const ui_model_t *m)
{
    char clock[16];
    int badge_x;
    int w;

    gfx_fill(c, 0, 0, c->width, 56, COL_PANEL);
    gfx_hline(c, 0, 55, c->width, COL_LINE);
    (void)gfx_text(c, 20, 18, "\351\252\221\350\241\214\350\256\260\345\275\225\344\273\252", COL_ACCENT, &k_font, 1U);

    switch (m->page) {
    case UI_PAGE_DASHBOARD: (void)gfx_text(c, 160, 18, "\344\273\252\350\241\250", COL_TEXT, &k_font, 1U); break;
    case UI_PAGE_HISTORY:   (void)gfx_text(c, 160, 18, "\345\216\206\345\217\262", COL_TEXT, &k_font, 1U); break;
    case UI_PAGE_TRACK:     (void)gfx_text(c, 160, 18, "\350\275\250\350\277\271", COL_TEXT, &k_font, 1U); break;
    default:                (void)gfx_text(c, 160, 18, "\350\256\276\347\275\256", COL_TEXT, &k_font, 1U); break;
    }

    fmt_clock(clock, sizeof(clock), m->utc, m->utc_valid);
    w = gfx_text_width(clock, &k_font, 1U);
    (void)gfx_text(c, c->width - 20 - w, 18, clock, COL_TEXT, &k_font, 1U);

    /* GPS badge */
    badge_x = c->width - 20 - w - 110;
    gfx_fill(c, badge_x, 14, 96, 28, COL_PANEL_HI);
    gfx_fill(c, badge_x, 14, 4, 28, gps_color(m->gps_state));
    (void)gfx_text(c, badge_x + 12, 20, ui_gps_text(m->gps_state), gps_color(m->gps_state),
                   &k_font, 1U);

    /* state pill */
    {
        const char *txt = ui_state_text(m->state);
        int tw = gfx_text_width(txt, &k_font, 1U);
        int sw = tw + ((m->state == APP_RECORDING) ? 48 : 24);
        int tx = 330;

        gfx_fill(c, 320, 12, sw, 32, state_color(m->state));
        if (m->state == APP_RECORDING) {
            gfx_fill(c, 330, 22, 10, 10, COL_BG);
            tx = 346;
        }
        (void)gfx_text(c, tx, 20, txt, COL_BG, &k_font, 1U);
    }
}

static void draw_footer(gfx_canvas_t *c, const ui_model_t *m)
{
    const char *hint = (m->input_hint != NULL) ? m->input_hint
                                               : "\346\227\213\350\275\254:\345\210\207\346\215\242  \347\237\255\346\214\211:\347\241\256\350\256\244  \351\225\277\346\214\211:\350\277\224\345\233\236";

    gfx_hline(c, 0, c->height - 30, c->width, COL_LINE);
    (void)gfx_text(c, 20, c->height - 24, hint, COL_DIM, &k_font, 1U);
    (void)gfx_text(c, c->width - 120, c->height - 24, "1/4 \351\241\265", COL_DIM, &k_font, 1U);
}

static void draw_stat(gfx_canvas_t *c, int x, int y, int w, int h, const char *label,
                      const char *value)
{
    gfx_card(c, x, y, w, h, COL_PANEL, COL_LINE);
    (void)gfx_text(c, x + 12, y + 8, label, COL_DIM, &k_font, 1U);
    (void)gfx_text(c, x + 12, y + 30, value, COL_TEXT, &k_font, 1U);
}

static void draw_dashboard(gfx_canvas_t *c, const ui_model_t *m)
{
    char buf[32];
    bool gps_ok = (m->gps_state == GPS_ST_VALID);
    uint16_t spd = unit_speed(m->speed_kmh_x100, m->cfg != NULL ? m->cfg->speed_unit : 0U);
    uint16_t avg = unit_speed(m->avg_speed_kmh_x100, m->cfg != NULL ? m->cfg->speed_unit : 0U);
    uint16_t maxv = unit_speed(m->max_speed_kmh_x100, m->cfg != NULL ? m->cfg->speed_unit : 0U);

    /* big speed card */
    gfx_card(c, 24, 72, 456, 200, COL_PANEL, COL_ACCENT);
    (void)gfx_text(c, 40, 84, "\351\200\237\345\272\246", COL_DIM, &k_font, 1U);
    fmt_speed(buf, sizeof(buf), spd, gps_ok);
    (void)gfx_text(c, 42, 112, buf, gps_ok ? COL_TEXT : COL_DIM, &k_big, 2U);
    (void)gfx_text(c, 360, 210,
                   (m->cfg != NULL && m->cfg->speed_unit == 1U) ? "mph" : "km/h",
                   COL_DIM, &k_font, 2U);
    {
        char pace[16];

        time_format_pace(m->avg_pace_s, pace, (int)sizeof(pace));
        (void)snprintf(buf, sizeof(buf), "\351\205\215\351\200\237 %s/km", pace);
        (void)gfx_text(c, 44, 240, buf, COL_DIM, &k_font, 1U);
    }

    /* stats */
    fmt_distance(buf, sizeof(buf), m->distance_m);
    draw_stat(c, 24, 288, 148, 72, "\350\267\235\347\246\273", buf);
    time_format_hms(m->active_s, buf, (int)sizeof(buf));
    draw_stat(c, 180, 288, 148, 72, "\346\227\266\351\227\264", buf);
    fmt_speed(buf, sizeof(buf), avg, gps_ok);
    draw_stat(c, 336, 288, 144, 72, "\345\271\263\345\235\207", buf);

    /* status banner */
    gfx_fill(c, 24, 372, 456, 64, COL_PANEL);
    gfx_fill(c, 24, 372, 4, 64, state_color(m->state));
    if (m->flash_full) {
        (void)gfx_text(c, 40, 380, "\345\255\230\345\202\250\346\273\241", COL_RED, &k_font, 1U);
        (void)gfx_text(c, 40, 404, "\345\267\262\345\201\234\346\255\242\345\206\231\345\205\245\350\275\250\350\277\271", COL_DIM, &k_font, 1U);
    } else if (!m->flash_ok) {
        (void)gfx_text(c, 40, 380, "\345\255\230\345\202\250\346\225\205\351\232\234", COL_RED, &k_font, 1U);
        (void)gfx_text(c, 40, 404, "\346\225\260\346\215\256\345\217\257\350\203\275\346\234\252\344\277\235\345\255\230", COL_DIM, &k_font, 1U);
    } else if (gps_ok) {
        (void)gfx_text(c, 40, 380, "\350\275\250\350\277\271\350\256\260\345\275\225\346\255\243\345\270\270", COL_GREEN, &k_font, 1U);
        (void)gfx_text(c, 40, 404, "\345\256\232\344\275\215\346\234\211\346\225\210\357\274\214\346\255\243\345\234\250\347\264\257\347\247\257\351\207\214\347\250\213", COL_DIM, &k_font, 1U);
    } else {
        (void)gfx_text(c, 40, 380, "\345\256\232\344\275\215\346\225\260\346\215\256\344\270\215\345\217\257\347\224\250", COL_AMBER, &k_font, 1U);
        (void)gfx_text(c, 40, 404, "\351\207\214\347\250\213\344\270\215\347\264\257\345\212\240\357\274\214\347\225\214\351\235\242\344\273\215\345\217\257\346\223\215\344\275\234", COL_DIM, &k_font, 1U);
    }

    /* environment */
    gfx_card(c, 520, 72, 256, 140, COL_PANEL, COL_GREEN);
    (void)gfx_text(c, 536, 84, "\346\270\251\345\272\246", COL_DIM, &k_font, 1U);
    if (m->env_valid) {
        (void)snprintf(buf, sizeof(buf), "%d.%d C", m->temp_x10 / 10, m->temp_x10 % 10);
    } else {
        (void)snprintf(buf, sizeof(buf), "--.- C");
    }
    (void)gfx_text(c, 536, 108, buf, COL_TEXT, &k_font, 1U);
    (void)gfx_text(c, 536, 140, "\346\271\277\345\272\246", COL_DIM, &k_font, 1U);
    (void)snprintf(buf, sizeof(buf), m->env_valid ? "%u %%" : "-- %%", (unsigned)m->humidity);
    (void)gfx_text(c, 536, 164, buf, COL_TEXT, &k_font, 1U);

    /* light */
    gfx_card(c, 520, 220, 256, 100, COL_PANEL, COL_AMBER);
    (void)gfx_text(c, 536, 232, "\345\205\211\347\205\247", COL_DIM, &k_font, 1U);
    (void)snprintf(buf, sizeof(buf), "%u %%", (unsigned)m->light_pct);
    (void)gfx_text(c, 700, 232, buf, COL_TEXT, &k_font, 1U);
    gfx_bar(c, 536, 264, 224, 18, m->light_pct, COL_PANEL_HI, COL_AMBER);

    /* motion */
    gfx_card(c, 520, 328, 256, 108, COL_PANEL, COL_ACCENT);
    (void)gfx_text(c, 536, 340, "\345\247\277\346\200\201", COL_DIM, &k_font, 1U);
    if (m->mpu_ok) {
        (void)snprintf(buf, sizeof(buf), "\344\277\257\344\273\260 %d.%d", m->pitch_x10 / 10, abs(m->pitch_x10 % 10));
        (void)gfx_text(c, 536, 364, buf, COL_TEXT, &k_font, 1U);
        (void)snprintf(buf, sizeof(buf), "\346\250\252\346\273\232 %d.%d", m->roll_x10 / 10, abs(m->roll_x10 % 10));
        (void)gfx_text(c, 536, 388, buf, COL_TEXT, &k_font, 1U);
    } else {
        (void)gfx_text(c, 536, 364, "\344\274\240\346\204\237\345\231\250\345\274\202\345\270\270", COL_RED, &k_font, 1U);
    }
    (void)snprintf(buf, sizeof(buf), "\345\206\262\345\207\273 %u", (unsigned)m->crash_count);
    (void)gfx_text(c, 536, 410, buf, COL_DIM, &k_font, 1U);
}

static void draw_history(gfx_canvas_t *c, const ui_model_t *m)
{
    int row;
    int y = 118;

    gfx_fill(c, 24, 72, 752, 36, COL_PANEL_HI);
    (void)gfx_text(c, 36, 82, "\350\241\214\347\250\213", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 120, 82, "\346\227\245\346\234\237", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 340, 82, "\350\267\235\347\246\273", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 480, 82, "\346\227\266\351\225\277", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 620, 82, "\347\202\271\346\225\260", COL_DIM, &k_font, 1U);

    if (m->trip_count == 0U) {
        gfx_text_center(c, c->width / 2, 220, "\346\227\240\346\225\260\346\215\256", COL_DIM, &k_font, 2U);
        (void)gfx_text(c, 300, 270, "\345\256\214\346\210\220\344\270\200\346\254\241\350\256\260\345\275\225\345\220\216\345\234\250\350\277\231\351\207\214\346\237\245\347\234\213", COL_DIM, &k_font, 1U);
        return;
    }
    for (row = 0; row < (int)m->trip_count; row++) {
        const trip_info_t *t = &m->trips[row];
        char date[16];
        char dist[16];
        char dur[16];
        char pts[16];
        uint32_t y2 = (uint32_t)(y + row * 80);

        gfx_fill(c, 24, (int)y2, 752, 74, COL_PANEL);
        gfx_fill(c, 24, (int)y2, 4, 74,
                 (t->flags & TRIP_INFO_FLAG_SUMMARY) ? COL_GREEN : COL_AMBER);
        (void)snprintf(pts, sizeof(pts), "#%u", (unsigned)(row + 1));
        (void)gfx_text(c, 36, (int)y2 + 24, pts, COL_TEXT, &k_font, 1U);

        fmt_date(date, sizeof(date), t->start_utc);
        (void)gfx_text(c, 120, (int)y2 + 24, date, COL_TEXT, &k_font, 1U);
        fmt_distance(dist, sizeof(dist), t->distance_m);
        (void)gfx_text(c, 340, (int)y2 + 24, dist, COL_TEXT, &k_font, 1U);
        time_format_hms(t->moving_s, dur, (int)sizeof(dur));
        (void)gfx_text(c, 480, (int)y2 + 24, dur, COL_TEXT, &k_font, 1U);
        (void)snprintf(pts, sizeof(pts), "%u", (unsigned)t->points);
        (void)gfx_text(c, 620, (int)y2 + 24, pts, COL_TEXT, &k_font, 1U);
        (void)gfx_text(c, 700, (int)y2 + 24,
                       (t->flags & TRIP_INFO_FLAG_SUMMARY) ? "\345\256\214\346\210\220" : "\346\234\252\345\256\214\346\210\220",
                       (t->flags & TRIP_INFO_FLAG_SUMMARY) ? COL_DIM : COL_AMBER, &k_font, 1U);
    }
}

static void draw_track(gfx_canvas_t *c, const ui_model_t *m)
{
    const int px = 24;
    const int py = 72;
    const int pw = 600;
    const int ph = 356;
    int32_t min_lat;
    int32_t max_lat;
    int32_t min_lon;
    int32_t max_lon;
    int i;
    char buf[32];

    gfx_fill(c, px, py, pw, ph, COL_PANEL);
    gfx_outline(c, px, py, pw, ph, COL_LINE);
    for (i = 1; i < 6; i++) {
        gfx_fill(c, px + i * pw / 6, py, 1, ph, COL_PANEL_HI);
        gfx_fill(c, px, py + i * ph / 6, pw, 1, COL_PANEL_HI);
    }

    if (m->track_count < 2U) {
        gfx_text_center(c, px + pw / 2, py + ph / 2 - 20, "\346\227\240\346\225\260\346\215\256", COL_DIM, &k_font, 2U);
        (void)gfx_text(c, px + 150, py + ph / 2 + 30, "\345\274\200\345\247\213\350\256\260\345\275\225\345\220\216\347\224\237\346\210\220\350\275\250\350\277\271", COL_DIM, &k_font, 1U);
        return;
    }

    min_lat = max_lat = m->track_lat[0];
    min_lon = max_lon = m->track_lon[0];
    for (i = 1; i < (int)m->track_count; i++) {
        if (m->track_lat[i] < min_lat) min_lat = m->track_lat[i];
        if (m->track_lat[i] > max_lat) max_lat = m->track_lat[i];
        if (m->track_lon[i] < min_lon) min_lon = m->track_lon[i];
        if (m->track_lon[i] > max_lon) max_lon = m->track_lon[i];
    }
    if ((max_lat - min_lat) < 10) {
        max_lat = min_lat + 10;
    }
    if ((max_lon - min_lon) < 10) {
        max_lon = min_lon + 10;
    }

    for (i = 1; i < (int)m->track_count; i++) {
        int x0 = px + 12 + (int)(((int64_t)(m->track_lon[i - 1] - min_lon) * (pw - 24)) /
                                (max_lon - min_lon));
        int y0 = py + ph - 12 - (int)(((int64_t)(m->track_lat[i - 1] - min_lat) * (ph - 24)) /
                                      (max_lat - min_lat));
        int x1 = px + 12 + (int)(((int64_t)(m->track_lon[i] - min_lon) * (pw - 24)) /
                                 (max_lon - min_lon));
        int y1 = py + ph - 12 - (int)(((int64_t)(m->track_lat[i] - min_lat) * (ph - 24)) /
                                      (max_lat - min_lat));

        gfx_line(c, x0, y0, x1, y1, COL_ACCENT);
    }
    /* start / current markers */
    {
        int x0 = px + 12 + (int)(((int64_t)(m->track_lon[0] - min_lon) * (pw - 24)) /
                                 (max_lon - min_lon));
        int y0 = py + ph - 12 - (int)(((int64_t)(m->track_lat[0] - min_lat) * (ph - 24)) /
                                      (max_lat - min_lat));
        int x1 = px + 12 + (int)(((int64_t)(m->track_lon[m->track_count - 1U] - min_lon) * (pw - 24)) /
                                 (max_lon - min_lon));
        int y1 = py + ph - 12 - (int)(((int64_t)(m->track_lat[m->track_count - 1U] - min_lat) * (ph - 24)) /
                                      (max_lat - min_lat));

        gfx_fill(c, x0 - 6, y0 - 6, 12, 12, COL_GREEN);
        gfx_fill(c, x1 - 6, y1 - 6, 12, 12, COL_RED);
    }

    gfx_card(c, 640, 72, 136, 120, COL_PANEL, COL_ACCENT);
    (void)gfx_text(c, 652, 84, "\347\202\271\346\225\260", COL_DIM, &k_font, 1U);
    (void)snprintf(buf, sizeof(buf), "%u", (unsigned)m->track_count);
    (void)gfx_text(c, 652, 108, buf, COL_TEXT, &k_font, 1U);
    (void)gfx_text(c, 652, 140, "\350\265\267\347\202\271", COL_GREEN, &k_font, 1U);
    (void)gfx_text(c, 652, 164, "\347\273\210\347\202\271", COL_RED, &k_font, 1U);

    gfx_card(c, 640, 204, 136, 224, COL_PANEL, COL_LINE);
    (void)gfx_text(c, 652, 216, "\350\267\235\347\246\273", COL_DIM, &k_font, 1U);
    fmt_distance(buf, sizeof(buf), m->distance_m);
    (void)gfx_text(c, 652, 240, buf, COL_TEXT, &k_font, 1U);
    (void)gfx_text(c, 652, 276, "\346\234\200\351\253\230", COL_DIM, &k_font, 1U);
    fmt_speed(buf, sizeof(buf), unit_speed(m->max_speed_kmh_x100,
                                           m->cfg != NULL ? m->cfg->speed_unit : 0U),
              m->gps_state == GPS_ST_VALID);
    (void)gfx_text(c, 652, 300, buf, COL_TEXT, &k_font, 1U);
    (void)gfx_text(c, 652, 336, "\350\275\250\350\277\271\344\270\272\345\261\200\351\203\250", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 652, 360, "\345\235\220\346\240\207\346\212\225\345\275\261", COL_DIM, &k_font, 1U);
    (void)gfx_text(c, 652, 384, "\346\227\240\351\201\223\350\267\257\345\272\225\345\233\276", COL_DIM, &k_font, 1U);
}

static void draw_settings(gfx_canvas_t *c, const ui_model_t *m)
{
    static const char *const labels[UI_SETTINGS_ITEMS] = {
        "\344\272\256\345\272\246", "\350\266\205\346\227\266", "\351\227\264\351\232\224", "\345\215\225\344\275\215", "\347\201\265\346\225\217\345\272\246", "\344\277\235\345\255\230", "\345\205\263\344\272\216"
    };
    char values[UI_SETTINGS_ITEMS][24];
    int i;
    const app_config_t *cfg = m->cfg;

    (void)snprintf(values[0], sizeof(values[0]), "%u %%", (unsigned)(cfg ? cfg->brightness : 0U));
    (void)snprintf(values[1], sizeof(values[1]), "%u s", (unsigned)(cfg ? cfg->gps_timeout_s : 0U));
    (void)snprintf(values[2], sizeof(values[2]), "%u s", (unsigned)(cfg ? cfg->log_interval_s : 0U));
    (void)snprintf(values[3], sizeof(values[3]), "%s",
                   (cfg != NULL && cfg->speed_unit == 1U) ? "mph" : "km/h");
    (void)snprintf(values[4], sizeof(values[4]), "%s",
                   (cfg != NULL && cfg->crash_sensitivity == 1U) ? "\344\275\216" :
                   ((cfg != NULL && cfg->crash_sensitivity == 3U) ? "\351\253\230" : "\344\270\255"));
    (void)snprintf(values[5], sizeof(values[5]), "\347\241\256\350\256\244");
    (void)snprintf(values[6], sizeof(values[6]), "V%u.%u", APP_VERSION_MAJOR, APP_VERSION_MINOR);

    for (i = 0; i < (int)UI_SETTINGS_ITEMS; i++) {
        int y = 80 + i * 50;
        bool sel = (i == (int)m->menu_index);

        gfx_fill(c, 24, y, 752, 44, sel ? COL_PANEL_HI : COL_PANEL);
        if (sel) {
            gfx_fill(c, 24, y, 6, 44, COL_ACCENT);
        }
        (void)gfx_text(c, 44, y + 14, labels[i], sel ? COL_TEXT : COL_DIM, &k_font, 1U);
        {
            int w = gfx_text_width(values[i], &k_font, 1U);

            (void)gfx_text(c, 756 - w, y + 14, values[i], sel ? COL_ACCENT : COL_TEXT, &k_font,
                           1U);
        }
    }
}

static void draw_crash_modal(gfx_canvas_t *c, const ui_model_t *m)
{
    int bx = (c->width - 520) / 2;
    int by = (c->height - 240) / 2;
    char buf[32];

    /* dim the page with a sparse checkerboard (no alpha blending in RGB565) */
    {
        int y;

        for (y = 56; y < c->height - 30; y += 2) {
            int x;

            for (x = (y & 2); x < c->width; x += 4) {
                gfx_pixel(c, x, y, COL_BG);
            }
        }
    }
    gfx_fill(c, bx, by, 520, 240, COL_PANEL);
    gfx_outline(c, bx, by, 520, 240, COL_RED);
    gfx_hline(c, bx, by, 520, COL_RED);
    (void)gfx_text(c, bx + 28, by + 24, "\346\243\200\346\265\213\345\210\260\345\206\262\345\207\273", COL_RED, &k_font, 2U);
    (void)snprintf(buf, sizeof(buf), "\345\263\260\345\200\274 %u.%u g", (unsigned)(m->crash_peak_g_x10 / 10U),
                   (unsigned)(m->crash_peak_g_x10 % 10U));
    (void)gfx_text(c, bx + 28, by + 90, buf, COL_TEXT, &k_font, 1U);
    (void)gfx_text(c, bx + 28, by + 118, "\350\257\267\347\241\256\350\256\244\346\230\257\345\220\246\346\221\224\345\200\222\357\274\214\350\257\257\346\212\245\345\260\206\350\242\253\345\277\275\347\225\245\343\200\202", COL_DIM, &k_font, 1U);

    gfx_fill(c, bx + 28, by + 168, 210, 48, COL_RED);
    gfx_text_center(c, bx + 133, by + 182, "\347\241\256\350\256\244\346\221\224\345\200\222", COL_WHITE, &k_font, 1U);
    gfx_fill(c, bx + 282, by + 168, 210, 48, COL_PANEL_HI);
    gfx_text_center(c, bx + 387, by + 182, "\350\257\257\346\212\245", COL_TEXT, &k_font, 1U);
}

void ui_render(const ui_model_t *m, uint16_t *fb, int width, int height)
{
    gfx_canvas_t c;

    c.pixels = fb;
    c.width = width;
    c.height = height;
    gfx_clear(&c, COL_BG);
    draw_header(&c, m);

    switch (m->page) {
    case UI_PAGE_DASHBOARD: draw_dashboard(&c, m); break;
    case UI_PAGE_HISTORY:   draw_history(&c, m); break;
    case UI_PAGE_TRACK:     draw_track(&c, m); break;
    case UI_PAGE_SETTINGS:  draw_settings(&c, m); break;
    default: break;
    }
    draw_footer(&c, m);

    if (m->crash_pending) {
        draw_crash_modal(&c, m);
    }
    if ((m->toast[0] != '\0') && ((int32_t)(m->toast_until_ms - m->now_ms) > 0)) {
        int w = gfx_text_width(m->toast, &k_font, 1U) + 40;

        gfx_fill(&c, (c.width - w) / 2, c.height - 80, w, 36, COL_PANEL_HI);
        gfx_text_center(&c, c.width / 2, c.height - 70, m->toast, COL_TEXT, &k_font, 1U);
    }
}
