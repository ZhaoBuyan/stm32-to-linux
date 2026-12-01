#include "app_controller.h"

#include <stdio.h>
#include <string.h>

#include "bytes.h"
#include "event_store.h"
#include "util_time.h"

#define APP_LOG_TAG "APP"

/* ------------------------------------------------------------------------- */
/* small helpers                                                             */
/* ------------------------------------------------------------------------- */

static void toast(app_t *app, const char *text, uint32_t now_ms)
{
    (void)snprintf(app->toast, sizeof(app->toast), "%s", text);
    app->toast_until = now_ms + 2500U;
}

static void send_result(app_t *app, uint8_t cmd, uint8_t seq, uint8_t result,
                        const uint8_t *data, uint16_t len)
{
    uint8_t frame[96];
    uint16_t n;

    if (app->plat->uart_console_tx == NULL) {
        return;
    }
    n = proto_encode_result(cmd, seq, result, data, len, frame, sizeof(frame));
    if (n > 0U) {
        app->plat->uart_console_tx(frame, n);
    }
}

static void record_event(app_t *app, uint8_t type, uint8_t severity, uint16_t value)
{
    uint32_t utc = app->fix.utc;

    if (utc == 0U) {
        utc = app->plat->rtc_get_epoch != NULL ? app->plat->rtc_get_epoch() : 0U;
    }
    if ((app->flash != NULL) && !event_store_append(app->flash, type, severity, value, utc)) {
        app->flash_errors++;
    }
}

static void refresh_history(app_t *app)
{
    app->trip_count = trip_store_list(&app->trips, app->trip_list, APP_HISTORY_ROWS);
}

/* ------------------------------------------------------------------------- */
/* FSM                                                                       */
/* ------------------------------------------------------------------------- */

static void fsm_action(void *ctx, app_state_t from, app_state_t to, fsm_event_t ev,
                       uint32_t now_ms)
{
    app_t *app = (app_t *)ctx;

    (void)from;
    (void)ev;
    (void)now_ms;
    app->state = to;
    if (to == APP_FAULT) {
        toast(app, "\347\263\273\347\273\237\346\225\205\351\232\234\357\274\214\350\257\267\346\243\200\346\237\245\345\244\226\350\256\276", now_ms);
    }
}

static void fsm_post(app_t *app, fsm_event_t ev, uint32_t now_ms)
{
    (void)trip_fsm_dispatch(&app->fsm, ev, now_ms);
}

/* ------------------------------------------------------------------------- */
/* trip lifecycle                                                            */
/* ------------------------------------------------------------------------- */

static uint8_t trip_start(app_t *app, uint32_t now_ms)
{
    uint32_t id;
    uint32_t utc;
    int slot;

    if (app->state != APP_READY) {
        return RES_BAD_STATE;
    }
    utc = (app->gps_state == GPS_ST_VALID) ? app->fix.utc : 0U;
    id = (utc != 0U) ? utc : (now_ms / 1000U + 1U);
    slot = trip_store_begin(&app->trips, id, utc, now_ms);
    if (slot < 0) {
        app->flash_errors++;
        toast(app, "\345\255\230\345\202\250\346\225\205\351\232\234\357\274\214\346\227\240\346\263\225\345\274\200\345\247\213", now_ms);
        return RES_INTERNAL;
    }
    app->trip_id = id;
    app->trip_slot = (int8_t)slot;
    app->trip_start_ms = now_ms;
    app->last_log_ms = now_ms;
    app->last_logged_utc = 0U;
    app->logged_points = 0U;
    app->log_degraded = false;
    app->log_full = false;
    app->track_count = 0U;
    app->crash_count = 0U;
    trip_stats_begin(&app->stats, utc, now_ms);
    fsm_post(app, FSM_EV_START, now_ms);
    toast(app, "\345\274\200\345\247\213\350\256\260\345\275\225", now_ms);
    return RES_OK;
}

static uint8_t trip_pause(app_t *app, uint32_t now_ms)
{
    if (app->state != APP_RECORDING) {
        return RES_BAD_STATE;
    }
    trip_stats_pause(&app->stats, now_ms);
    fsm_post(app, FSM_EV_PAUSE, now_ms);
    toast(app, "\345\267\262\346\232\202\345\201\234", now_ms);
    return RES_OK;
}

static uint8_t trip_resume(app_t *app, uint32_t now_ms)
{
    if (app->state != APP_PAUSED) {
        return RES_BAD_STATE;
    }
    trip_stats_resume(&app->stats, now_ms);
    fsm_post(app, FSM_EV_RESUME, now_ms);
    toast(app, "\347\273\247\347\273\255\350\256\260\345\275\225", now_ms);
    return RES_OK;
}

static uint8_t trip_stop(app_t *app, uint32_t now_ms)
{
    uint8_t result = RES_OK;

    if ((app->state != APP_RECORDING) && (app->state != APP_PAUSED)) {
        return RES_BAD_STATE;
    }
    trip_stats_pause(&app->stats, now_ms);
    fsm_post(app, FSM_EV_STOP, now_ms);
    {
        uint32_t end_utc = (app->fix.utc != 0U) ? app->fix.utc : 0U;

        if (!trip_store_finish(&app->trips, end_utc, app->stats.distance_m,
                               app->stats.active_ms / 1000U, (uint16_t)app->stats.points,
                               (uint16_t)app->stats.max_speed_kmh_x100,
                               (uint8_t)app->crash_count)) {
            app->flash_errors++;
            toast(app, "\344\277\235\345\255\230\345\244\261\350\264\245", now_ms);
            fsm_post(app, FSM_EV_FINISH_FAIL, now_ms);
            result = RES_INTERNAL;
        } else {
            toast(app, "\345\267\262\344\277\235\345\255\230", now_ms);
            fsm_post(app, FSM_EV_FINISH_DONE, now_ms);
        }
    }
    refresh_history(app);
    return result;
}

/* ------------------------------------------------------------------------- */
/* GNSS                                                                      */
/* ------------------------------------------------------------------------- */

static void on_valid_fix(app_t *app, const gps_fix_t *fix, uint32_t now_ms)
{
    uint32_t delta = 0U;
    bool accepted;

    /* absolute time discipline for the RTC, at most once a minute */
    if ((fix->utc != 0U) && (app->plat->rtc_set_epoch != NULL) &&
        ((app->rtc_sync_ms == 0U) || ((uint32_t)(now_ms - app->rtc_sync_ms) > 60000U))) {
        uint32_t rtc = (app->plat->rtc_get_epoch != NULL) ? app->plat->rtc_get_epoch() : 0U;

        if ((rtc == 0U) || ((rtc > fix->utc) ? (rtc - fix->utc) : (fix->utc - rtc)) > 2U) {
            if (app->plat->rtc_set_epoch(fix->utc)) {
                app->health.rtc_ok = true;
            }
        }
        app->rtc_sync_ms = now_ms;
    }

    if (app->state != APP_RECORDING) {
        return;
    }
    accepted = trip_stats_add_fix(&app->stats, fix, &delta);
    if (!accepted) {
        return;
    }

    if (app->track_count < APP_TRACK_POINTS) {
        app->track_lat[app->track_count] = fix->lat_e7;
        app->track_lon[app->track_count] = fix->lon_e7;
        app->track_count++;
    } else {
        memmove(&app->track_lat[0], &app->track_lat[1],
                sizeof(app->track_lat[0]) * (APP_TRACK_POINTS - 1U));
        memmove(&app->track_lon[0], &app->track_lon[1],
                sizeof(app->track_lon[0]) * (APP_TRACK_POINTS - 1U));
        app->track_lat[APP_TRACK_POINTS - 1U] = fix->lat_e7;
        app->track_lon[APP_TRACK_POINTS - 1U] = fix->lon_e7;
    }

    if (app->log_full || app->log_degraded) {
        return;
    }
    /* one flash record per configured interval, driven by UTC when available */
    if ((fix->utc != 0U) && (app->last_logged_utc != 0U)) {
        uint8_t interval = (app->cfg.log_interval_s == 0U) ? 1U : app->cfg.log_interval_s;

        if ((fix->utc - app->last_logged_utc) < interval) {
            return;
        }
    }
    {
        trip_point_t pt;

        pt.t_offset_s = (fix->utc != 0U && app->stats.start_utc != 0U)
                            ? (fix->utc - app->stats.start_utc)
                            : (uint32_t)((now_ms - app->trip_start_ms) / 1000U);
        pt.lat_e7 = fix->lat_e7;
        pt.lon_e7 = fix->lon_e7;
        pt.speed_kmh_x100 = fix->speed_kmh_x100;
        pt.tag = 0U;
        pt.flags = 0x01U;

        if (!trip_store_append(&app->trips, &pt)) {
            if (app->trips.written >= trip_store_capacity()) {
                app->log_full = true;
                toast(app, "\345\255\230\345\202\250\346\273\241\357\274\214\345\267\262\345\201\234\346\255\242\345\206\231\345\205\245", now_ms);
                record_event(app, EVENT_TYPE_STORAGE_FULL, 2U, 0U);
            } else {
                app->log_degraded = true;
                app->flash_errors++;
                toast(app, "\345\206\231\345\205\245\345\244\261\350\264\245\357\274\214\350\256\260\345\275\225\351\231\215\347\272\247", now_ms);
                record_event(app, EVENT_TYPE_FLASH_FAULT, 3U, 0U);
            }
            return;
        }
        app->logged_points++;
        app->last_logged_utc = fix->utc;
        app->last_log_ms = now_ms;
    }
}

static void gps_set_state(app_t *app, gps_state_t st, uint32_t now_ms)
{
    if (app->gps_state == st) {
        return;
    }
    app->gps_state = st;
    if ((st == GPS_ST_STALE) || (st == GPS_ST_INVALID) || (st == GPS_ST_NO_DATA)) {
        fsm_post(app, FSM_EV_GPS_LOST, now_ms);
    } else if (st == GPS_ST_VALID) {
        fsm_post(app, FSM_EV_GPS_OK, now_ms);
    }
}

void app_feed_gps(app_t *app, const uint8_t *data, uint16_t len, uint32_t now_ms)
{
    uint16_t i;

    if ((data == NULL) || (len == 0U)) {
        return;
    }
    app->last_gps_byte_ms = now_ms;
    for (i = 0U; i < len; i++) {
        gps_fix_t fix;
        nmea_event_t ev = nmea_feed(&app->nmea, data[i], &fix, now_ms);

        switch (ev) {
        case NMEA_EV_RMC:
            app->gps_frames++;
#if (GPS_RAW_DEBUG != 0)
            if (app->plat->log != NULL) {
                char dbg[128];

                (void)snprintf(dbg, sizeof(dbg), "[nmea] %s\r\n", app->nmea.line);
                app->plat->log(dbg);
            }
#endif
            app->fix = fix;
            app->last_fix_ms = now_ms;
            if (fix.valid) {
                gps_set_state(app, GPS_ST_VALID, now_ms);
                on_valid_fix(app, &fix, now_ms);
            } else {
                app->fix.valid = false;
                gps_set_state(app, GPS_ST_INVALID, now_ms);
            }
            break;
        case NMEA_EV_BAD_CHECKSUM:
        case NMEA_EV_BAD_FORMAT:
        case NMEA_EV_OVERFLOW:
            app->gps_bad++;
#if (GPS_RAW_DEBUG != 0)
            if (app->plat->log != NULL) {
                char dbg[128];

                (void)snprintf(dbg, sizeof(dbg), "[nmea?] %s\r\n", app->nmea.line);
                app->plat->log(dbg);
            }
#endif
            break;
        default:
            break;
        }
    }
}

static void gps_tick(app_t *app, uint32_t now_ms)
{
    uint32_t timeout_ms = (uint32_t)app->cfg.gps_timeout_s * 1000U;

    if (timeout_ms < 3000U) {
        timeout_ms = 3000U;
    }
    if (app->gps_state == GPS_ST_VALID) {
        if ((uint32_t)(now_ms - app->last_fix_ms) > timeout_ms) {
            gps_set_state(app, GPS_ST_STALE, now_ms);
        }
    } else if (app->gps_state == GPS_ST_STALE) {
        /* stays stale until a fresh valid sentence arrives */
    }
}

/* ------------------------------------------------------------------------- */
/* PC protocol                                                               */
/* ------------------------------------------------------------------------- */

static uint16_t compose_status(const app_t *app, uint8_t *out)
{
    uint16_t flags = 0U;

    if (app->health.flash_ok) flags |= 0x0001U;
    if (app->health.mpu_ok) flags |= 0x0002U;
    if (app->health.dht_ok) flags |= 0x0004U;
    if (app->state == APP_RECORDING) flags |= 0x0008U;
    if (app->log_degraded) flags |= 0x0010U;
    if (app->log_full) flags |= 0x0020U;
    if (app->crash_pending) flags |= 0x0040U;
    if (app->health.rtc_ok) flags |= 0x0080U;

    out[0] = (uint8_t)app->state;
    out[1] = (uint8_t)app->gps_state;
    wr_u16(&out[2], flags);
    wr_u16(&out[4], app->fix.speed_kmh_x100);
    wr_u16(&out[6], trip_stats_avg_speed_x100(&app->stats));
    wr_u16(&out[8], (uint16_t)app->stats.max_speed_kmh_x100);
    wr_u32(&out[10], app->stats.distance_m);
    wr_u32(&out[14], app->stats.active_ms / 1000U);
    wr_u32(&out[18], app->fix.utc);
    wr_i32(&out[22], app->fix.lat_e7);
    wr_i32(&out[26], app->fix.lon_e7);
    wr_u16(&out[30], (uint16_t)app->dht.temp_x10);
    out[32] = app->dht.humidity;
    out[33] = app->light.percent;
    out[34] = (uint8_t)app->crash_count;
    wr_u16(&out[35], (uint16_t)app->logged_points);
    out[37] = app->page;
    return 38U;
}

static uint16_t compose_trip(const trip_info_t *t, uint8_t *out)
{
    out[0] = t->slot;
    out[1] = t->flags;
    wr_u32(&out[2], t->start_utc);
    wr_u32(&out[6], t->distance_m);
    wr_u16(&out[10], (uint16_t)(t->moving_s > 0xFFFFU ? 0xFFFFU : t->moving_s));
    wr_u16(&out[12], t->points);
    return 14U;
}

static void handle_frame(const proto_frame_t *f, void *ctx)
{
    app_t *app = (app_t *)ctx;
    uint8_t buf[PROTO_MAX_PAYLOAD];
    uint32_t now = app->plat->now_ms();

    app->pc_frames++;
    switch (f->cmd) {
    case CMD_GET_INFO: {
        static const char name[8] = {'B', 'I', 'K', 'E', '-', 'F', '4', '\0'};
        uint16_t n = 0U;
        uint16_t caps = 0x007FU;

        memcpy(&buf[0], name, 8U);
        n = 8U;
        buf[n++] = APP_VERSION_MAJOR;
        buf[n++] = APP_VERSION_MINOR;
        buf[n++] = APP_VERSION_PATCH;
        wr_u16(&buf[n], caps);
        n += 2U;
        buf[n++] = (uint8_t)TRIP_SLOT_COUNT;
        buf[n++] = (uint8_t)(trip_store_capacity() / 1000U);
        send_result(app, f->cmd, f->seq, RES_OK, buf, n);
        break;
    }
    case CMD_GET_STATUS: {
        uint16_t n = compose_status(app, buf);

        send_result(app, f->cmd, f->seq, RES_OK, buf, n);
        break;
    }
    case CMD_GET_CONFIG:
        buf[0] = app->cfg.brightness;
        buf[1] = app->cfg.gps_timeout_s;
        buf[2] = app->cfg.log_interval_s;
        buf[3] = app->cfg.speed_unit;
        buf[4] = app->cfg.crash_sensitivity;
        buf[5] = app->cfg.flags;
        send_result(app, f->cmd, f->seq, RES_OK, buf, 6U);
        break;
    case CMD_SET_CONFIG: {
        app_config_t cfg = app->cfg;

        if (f->len < 6U) {
            send_result(app, f->cmd, f->seq, RES_BAD_PARAM, NULL, 0U);
            break;
        }
        cfg.brightness = f->payload[0];
        cfg.gps_timeout_s = f->payload[1];
        cfg.log_interval_s = f->payload[2];
        cfg.speed_unit = f->payload[3];
        cfg.crash_sensitivity = f->payload[4];
        cfg.flags = f->payload[5];
        app_config_sanitize(&cfg);
        if (!config_store_save(app->flash, &app->cfg_store, &cfg)) {
            send_result(app, f->cmd, f->seq, RES_INTERNAL, NULL, 0U);
            break;
        }
        app->cfg = cfg;
        crash_detect_set_sensitivity(&app->crash, cfg.crash_sensitivity);
        send_result(app, f->cmd, f->seq, RES_OK, NULL, 0U);
        break;
    }
    case CMD_START_TRIP:
        send_result(app, f->cmd, f->seq, trip_start(app, now), NULL, 0U);
        break;
    case CMD_PAUSE_TRIP:
        send_result(app, f->cmd, f->seq, trip_pause(app, now), NULL, 0U);
        break;
    case CMD_RESUME_TRIP:
        send_result(app, f->cmd, f->seq, trip_resume(app, now), NULL, 0U);
        break;
    case CMD_STOP_TRIP:
        send_result(app, f->cmd, f->seq, trip_stop(app, now), NULL, 0U);
        break;
    case CMD_LIST_TRIPS: {
        trip_info_t list[TRIP_SLOT_COUNT];
        uint8_t count = trip_store_list(&app->trips, list, TRIP_SLOT_COUNT);
        uint16_t n = 0U;
        uint8_t i;

        buf[n++] = count;
        for (i = 0U; (i < count) && ((n + 14U) <= PROTO_MAX_PAYLOAD); i++) {
            n = (uint16_t)(n + compose_trip(&list[i], &buf[n]));
        }
        send_result(app, f->cmd, f->seq, (count == 0U) ? RES_NO_DATA : RES_OK, buf, n);
        break;
    }
    case CMD_READ_TRIP_CHUNK: {
        uint8_t idx;
        uint16_t offset;
        uint8_t count;
        trip_point_t pts[4];
        uint8_t got;
        uint16_t n = 0U;
        uint8_t i;

        if (f->len < 4U) {
            send_result(app, f->cmd, f->seq, RES_BAD_PARAM, NULL, 0U);
            break;
        }
        idx = f->payload[0];
        offset = rd_u16(&f->payload[1]);
        count = f->payload[3];
        if ((idx >= TRIP_SLOT_COUNT) || (count == 0U)) {
            send_result(app, f->cmd, f->seq, RES_BAD_PARAM, NULL, 0U);
            break;
        }
        if (count > 3U) {
            count = 3U; /* 5 + 3*15 = 50 bytes, fits the 64 byte payload limit */
        }
        got = trip_store_read_points(&app->trips, idx, offset, count, pts);
        if (got == 0U) {
            send_result(app, f->cmd, f->seq, RES_NO_DATA, NULL, 0U);
            break;
        }
        buf[n++] = idx;
        wr_u16(&buf[n], offset);
        n += 2U;
        buf[n++] = got;
        for (i = 0U; i < got; i++) {
            wr_u32(&buf[n], pts[i].t_offset_s);
            wr_i32(&buf[n + 4], pts[i].lat_e7);
            wr_i32(&buf[n + 8], pts[i].lon_e7);
            wr_u16(&buf[n + 12], pts[i].speed_kmh_x100);
            buf[n + 14] = pts[i].flags;
            n = (uint16_t)(n + 15U);
        }
        send_result(app, f->cmd, f->seq, RES_OK, buf, n);
        break;
    }
    case CMD_GET_TRIP_SUMMARY: {
        trip_info_t info;
        uint8_t idx;

        if (f->len < 1U) {
            send_result(app, f->cmd, f->seq, RES_BAD_PARAM, NULL, 0U);
            break;
        }
        idx = f->payload[0];
        if (!trip_store_read_summary(&app->trips, idx, &info)) {
            send_result(app, f->cmd, f->seq, RES_NO_DATA, NULL, 0U);
            break;
        }
        compose_trip(&info, buf);
        send_result(app, f->cmd, f->seq, RES_OK, buf, 14U);
        break;
    }
    default:
        app->pc_errors++;
        send_result(app, f->cmd, f->seq, RES_BAD_PARAM, NULL, 0U);
        break;
    }
}

void app_feed_pc(app_t *app, const uint8_t *data, uint16_t len, uint32_t now_ms)
{
    if ((data == NULL) || (len == 0U)) {
        return;
    }
    proto_feed(&app->proto, data, len, now_ms);
}

/* ------------------------------------------------------------------------- */
/* input                                                                     */
/* ------------------------------------------------------------------------- */

static void crash_resolve(app_t *app, bool confirmed, uint32_t now_ms)
{
    if (confirmed) {
        record_event(app, EVENT_TYPE_CRASH, 3U, app->crash_peak_g_x10);
        app->crash_count++;
        toast(app, "\345\267\262\350\256\260\345\275\225\346\221\224\345\200\222\344\272\213\344\273\266", now_ms);
        if (app->plat->uart_console_tx != NULL) {
            uint8_t frame[32];
            uint8_t payload[5];
            uint16_t n;

            payload[0] = EVENT_TYPE_CRASH;
            payload[1] = 3U;
            wr_u16(&payload[2], app->crash_peak_g_x10);
            payload[4] = (uint8_t)(app->crash_count);
            n = proto_encode(CMD_EVENT_REPORT, 0U, payload, sizeof(payload), frame, sizeof(frame));
            if (n > 0U) {
                app->plat->uart_console_tx(frame, n);
            }
        }
    } else {
        toast(app, "\345\267\262\346\214\211\350\257\257\346\212\245\345\277\275\347\225\245", now_ms);
    }
    crash_detect_clear(&app->crash);
    app->crash_pending = false;
}

void app_on_ec11(app_t *app, ec11_event_t ev, uint32_t now_ms)
{
    if (ev == EC11_EV_NONE) {
        return;
    }
    if (app->crash_pending) {
        if ((ev == EC11_EV_CW) || (ev == EC11_EV_CCW)) {
            app->crash_choice = (uint8_t)(app->crash_choice ^ 1U);
        } else if (ev == EC11_EV_PRESS) {
            crash_resolve(app, app->crash_choice == 0U, now_ms);
        } else if (ev == EC11_EV_LONG) {
            crash_resolve(app, false, now_ms);
        }
        return;
    }

    switch (app->page) {
    case UI_PAGE_SETTINGS:
        if ((ev == EC11_EV_CW) || (ev == EC11_EV_CCW)) {
            int8_t dir = (ev == EC11_EV_CW) ? 1 : -1;
            int idx = (int)app->menu_index + dir;

            if (idx < 0) {
                idx = UI_SETTINGS_ITEMS - 1;
            }
            if (idx >= (int)UI_SETTINGS_ITEMS) {
                idx = 0;
            }
            app->menu_index = (uint8_t)idx;
        } else if (ev == EC11_EV_PRESS) {
            switch (app->menu_index) {
            case 0:
                app->cfg.brightness = (uint8_t)((app->cfg.brightness + 20U) % 120U);
                if (app->cfg.brightness > 100U) {
                    app->cfg.brightness = 20U;
                }
                break;
            case 1:
                app->cfg.gps_timeout_s = (uint8_t)((app->cfg.gps_timeout_s == 30U) ? 3U
                                                                                   : (app->cfg.gps_timeout_s + 1U));
                break;
            case 2:
                app->cfg.log_interval_s = (uint8_t)((app->cfg.log_interval_s >= 5U) ? 1U
                                                                                     : (app->cfg.log_interval_s + 1U));
                break;
            case 3:
                app->cfg.speed_unit = (uint8_t)(app->cfg.speed_unit ^ 1U);
                break;
            case 4:
                app->cfg.crash_sensitivity = (uint8_t)((app->cfg.crash_sensitivity % 3U) + 1U);
                crash_detect_set_sensitivity(&app->crash, app->cfg.crash_sensitivity);
                break;
            case 5:
                if (config_store_save(app->flash, &app->cfg_store, &app->cfg)) {
                    toast(app, "\351\205\215\347\275\256\345\267\262\344\277\235\345\255\230", now_ms);
                } else {
                    toast(app, "\344\277\235\345\255\230\345\244\261\350\264\245", now_ms);
                }
                break;
            default:
                toast(app, "BikeComputer V1.0", now_ms);
                break;
            }
        } else if (ev == EC11_EV_LONG) {
            app->page = UI_PAGE_DASHBOARD;
        }
        break;

    default:
        if ((ev == EC11_EV_CW) || (ev == EC11_EV_CCW)) {
            int8_t dir = (ev == EC11_EV_CW) ? 1 : -1;
            int page = (int)app->page + dir;

            if (page < 0) {
                page = (int)UI_PAGE_COUNT - 1;
            }
            if (page >= (int)UI_PAGE_COUNT) {
                page = 0;
            }
            app->page = (uint8_t)page;
            if (app->page == UI_PAGE_HISTORY) {
                refresh_history(app);
            }
        } else if (ev == EC11_EV_PRESS) {
            if (app->page == UI_PAGE_DASHBOARD) {
                if (app->state == APP_READY) {
                    (void)trip_start(app, now_ms);
                } else if (app->state == APP_RECORDING) {
                    (void)trip_pause(app, now_ms);
                } else if (app->state == APP_PAUSED) {
                    (void)trip_resume(app, now_ms);
                }
            }
        } else if (ev == EC11_EV_LONG) {
            if ((app->page == UI_PAGE_DASHBOARD) && trip_fsm_is_active(&app->fsm)) {
                (void)trip_stop(app, now_ms);
            } else {
                app->page = UI_PAGE_DASHBOARD;
            }
        }
        break;
    }
}

/* ------------------------------------------------------------------------- */
/* periodic tasks                                                            */
/* ------------------------------------------------------------------------- */

static void scan_key(app_t *app, app_key_t *k, bsp_pin_t pin,
                     uint16_t short_ev, uint16_t long_ev, uint32_t now_ms)
{
    /* KEY1 (PA0) and KEY2 (PC13) are wired to 3V3 through the push button and
     * pulled down by 4.7 k, so they are ACTIVE HIGH (opposite of the EC11
     * switch, which shorts to GND). */
    bool raw = app->plat->gpio_read(pin);

    if (raw != (k->stable != 0U)) {
        if ((uint32_t)(now_ms - k->change_ms) >= 20U) {
            k->stable = raw ? 1U : 0U;
            k->change_ms = now_ms;
            if (raw) {
                k->pressed = true;
                k->press_ms = now_ms;
                k->long_fired = false;
            } else {
                k->pressed = false;
                if (!k->long_fired && ((uint32_t)(now_ms - k->press_ms) >= 20U)) {
                    (void)event_queue_push(&app->events, short_ev, 0, now_ms);
                }
                k->long_fired = false;
            }
        }
        return;
    }
    k->change_ms = now_ms;
    if (k->pressed && !k->long_fired &&
        ((uint32_t)(now_ms - k->press_ms) >= 1200U)) {
        k->long_fired = true;
        (void)event_queue_push(&app->events, long_ev, 0, now_ms);
    }
}

static void task_input(uint32_t now_ms, void *ctx)
{
    app_t *app = (app_t *)ctx;

#if (APP_INPUT_MODE == APP_INPUT_EC11)
    ec11_event_t ev = ec11_poll(&app->ec11, now_ms);

    if (ev != EC11_EV_NONE) {
        (void)event_queue_push(&app->events, (uint16_t)ev, 0, now_ms);
    }
#else
    /* KEY1: short = confirm/start/pause, long = back/stop.
     * KEY2: short = next page/item, long = previous page. */
    scan_key(app, &app->key1, PIN_KEY1, (uint16_t)EVT_BTN_SHORT, (uint16_t)EVT_BTN_LONG,
             now_ms);
    scan_key(app, &app->key2, PIN_KEY2, (uint16_t)EVT_EC11_CW, (uint16_t)EVT_EC11_CCW,
             now_ms);
#endif
}

static void task_imu(uint32_t now_ms, void *ctx)
{
    app_t *app = (app_t *)ctx;
    motion_sample_t sample;

    if (!mpu6050_read(&app->mpu, &sample, now_ms)) {
        if (app->health.mpu_ok) {
            app->health.mpu_ok = false;
            record_event(app, EVENT_TYPE_SENSOR_FAULT, 2U, 1U);
        }
        return;
    }
    if (!app->health.mpu_ok) {
        app->health.mpu_ok = true;
    }
    if (app->crash_pending) {
        return;
    }
    {
        uint16_t peak = 0U;

        if (crash_detect_update(&app->crash, &sample, now_ms, &peak)) {
            app->crash_pending = true;
            app->crash_peak_g_x10 = peak;
            app->crash_pending_ms = now_ms;
            app->crash_choice = 0U;
        }
    }
}

static void task_env(uint32_t now_ms, void *ctx)
{
    app_t *app = (app_t *)ctx;

    if ((app->dht.last_read_ms == 0U) ||
        ((uint32_t)(now_ms - app->dht.last_read_ms) >= 2000U)) {
        if (!dht11_read(&app->dht, now_ms)) {
            app->health.dht_ok = false;
        } else {
            app->health.dht_ok = true;
        }
    }
    /* The AP3216C conversion blocks ~120 ms, so sample it at 1 Hz, not 2 Hz. */
    if ((app->last_light_ms == 0U) ||
        ((uint32_t)(now_ms - app->last_light_ms) >= 1000U)) {
        app->last_light_ms = now_ms;
        if (!light_read(&app->light)) {
            app->health.light_ok = false;
        } else {
            app->health.light_ok = true;
        }
#if (ALS_DEBUG != 0)
        if ((uint32_t)(now_ms - app->als_dbg_ms) >= 2000U) {
            char line[48];

            app->als_dbg_ms = now_ms;
            (void)snprintf(line, sizeof(line), "[als] raw=%u pct=%u%%\r\n",
                           (unsigned)app->light.raw, (unsigned)app->light.percent);
            if (app->plat->log != NULL) {
                app->plat->log(line);
            }
        }
#endif
    }
}

static void task_ui(uint32_t now_ms, void *ctx)
{
    app_t *app = (app_t *)ctx;
    ui_model_t m;
    uint16_t *fb;

    if ((app->plat->lcd_framebuffer == NULL) || (app->plat->lcd_framebuffer() == NULL)) {
        return;
    }
    fb = app->plat->lcd_framebuffer();
    app_compose_ui(app, &m, now_ms);
    ui_render(&m, fb, 800, 480);
    if (app->plat->lcd_present != NULL) {
        app->plat->lcd_present();
    }
    if (app->plat->log != NULL && (now_ms % 5000U) == 0U) {
        char line[96];

        app_format_status(app, line, (int)sizeof(line));
        app->plat->log(line);
    }
}

static void task_slow(uint32_t now_ms, void *ctx)
{
    app_t *app = (app_t *)ctx;

    if (app->state == APP_RECORDING) {
        trip_stats_tick(&app->stats, now_ms);
    }
    gps_tick(app, now_ms);
#if (GPS_DEBUG != 0)
    if ((uint32_t)(now_ms - app->gps_dbg_ms) >= 2000U) {
        char line[96];

        app->gps_dbg_ms = now_ms;
        (void)snprintf(line, sizeof(line),
                       "[gps] st=%d sent=%lu rmc=%lu badc=%lu badf=%lu spd=%u fix=%d\r\n",
                       (int)app->gps_state, (unsigned long)app->nmea.sentences,
                       (unsigned long)app->nmea.rmc_ok, (unsigned long)app->nmea.bad_checksum,
                       (unsigned long)app->nmea.bad_format, (unsigned)app->fix.speed_kmh_x100,
                       app->fix.valid ? 1 : 0);
        if (app->plat->log != NULL) {
            app->plat->log(line);
        }
    }
#endif
    if (app->crash_pending && ((uint32_t)(now_ms - app->crash_pending_ms) > CRASH_AUTO_CLEAR_MS)) {
        crash_resolve(app, false, now_ms);
    }
}

/* ------------------------------------------------------------------------- */
/* lifecycle                                                                 */
/* ------------------------------------------------------------------------- */

void app_init(app_t *app, const platform_t *plat, flash_if_t *flash)
{
    uint32_t now;

    memset(app, 0, sizeof(*app));
    app->plat = plat;
    app->flash = flash;
    app->page = UI_PAGE_DASHBOARD;
    app->trip_slot = -1;
    app->crash_choice = 0U;
    app_config_defaults(&app->cfg);

    now = plat->now_ms();
    nmea_init(&app->nmea);
    proto_init(&app->proto, handle_frame, app);
    event_queue_init(&app->events, plat->enter_critical, plat->exit_critical);
    scheduler_init(&app->sched);
    trip_store_init(&app->trips, flash);
    config_store_init(&app->cfg_store);
    app->health.flash_ok = (flash != NULL) && (flash->capacity >= 0x01000000UL);
    if (app->health.flash_ok) {
        if (config_store_load(flash, &app->cfg_store)) {
            app->cfg = app->cfg_store.cfg;
        }
        (void)trip_store_scan(&app->trips);
    } else {
        app->log_degraded = true;
    }
    refresh_history(app);

    ec11_init(&app->ec11, plat);
    app->key1.stable = plat->gpio_read(PIN_KEY1) ? 1U : 0U;
    app->key2.stable = plat->gpio_read(PIN_KEY2) ? 1U : 0U;
    app->key1.change_ms = now;
    app->key2.change_ms = now;
    app->mpu.plat = plat;
    app->mpu.addr = MPU6050_ADDR_DEFAULT;
    if (mpu6050_begin(&app->mpu, plat, MPU6050_ADDR_DEFAULT)) {
        app->health.mpu_ok = true;
        (void)mpu6050_calibrate(&app->mpu, 64U);
    } else {
        app->health.mpu_ok = false;
    }
    dht11_init(&app->dht, plat);
    light_init(&app->light, plat, 0U);
    crash_detect_init(&app->crash, app->cfg.crash_sensitivity);
    app->health.rtc_ok = (plat->rtc_get_epoch != NULL) && (plat->rtc_get_epoch() != 0U);

    trip_fsm_init(&app->fsm, fsm_action, app, now);
    app->state = APP_BOOT_SELFTEST;
    fsm_post(app, (app->health.flash_ok && app->health.mpu_ok) ? FSM_EV_INIT_OK : FSM_EV_INIT_FAIL,
             now);

    (void)scheduler_add(&app->sched, 5U, task_input, app);
    (void)scheduler_add(&app->sched, 20U, task_imu, app);
    (void)scheduler_add(&app->sched, 500U, task_env, app);
    (void)scheduler_add(&app->sched, 100U, task_ui, app);
    (void)scheduler_add(&app->sched, 1000U, task_slow, app);
}

void app_poll(app_t *app, uint32_t now_ms)
{
    event_t ev;
    uint8_t budget = 8U;

    proto_poll(&app->proto, now_ms);
    scheduler_run(&app->sched, now_ms);

    while ((budget-- > 0U) && event_queue_pop(&app->events, &ev)) {
        app_on_ec11(app, (ec11_event_t)ev.type, now_ms);
    }
}

void app_compose_ui(const app_t *app, ui_model_t *m, uint32_t now_ms)
{
    memset(m, 0, sizeof(*m));
    m->state = app->state;
    m->gps_state = app->gps_state;
    m->page = app->page;
    m->menu_index = app->menu_index;
    m->speed_kmh_x100 = app->fix.speed_kmh_x100;
    m->avg_speed_kmh_x100 = trip_stats_avg_speed_x100(&app->stats);
    m->max_speed_kmh_x100 = (uint16_t)app->stats.max_speed_kmh_x100;
    m->avg_pace_s = (uint16_t)trip_stats_avg_pace_sec_km(&app->stats);
    m->distance_m = app->stats.distance_m;
    m->active_s = app->stats.active_ms / 1000U;
    m->utc = app->fix.utc;
    m->utc_valid = app->fix.utc != 0U;
    m->temp_x10 = app->dht.temp_x10;
    m->humidity = app->dht.humidity;
    m->light_pct = app->light.percent;
    m->env_valid = app->dht.valid;
    m->pitch_x10 = app->mpu.pitch_x10;
    m->roll_x10 = app->mpu.roll_x10;
    m->mpu_ok = app->health.mpu_ok;
    m->crash_pending = app->crash_pending;
    m->crash_peak_g_x10 = app->crash_peak_g_x10;
    m->crash_count = (uint8_t)app->crash_count;
    m->flash_ok = app->health.flash_ok;
    m->flash_full = app->log_full;
    m->cfg = &app->cfg;
    m->now_ms = now_ms;
#if (APP_INPUT_MODE == APP_INPUT_KEYS)
    m->input_hint = "K1:\347\241\256\350\256\244/\345\274\200\345\247\213 \351\225\277\346\214\211:\350\277\224\345\233\236  K2:\345\210\207\346\215\242";
#else
    m->input_hint = NULL;
#endif
    m->toast_until_ms = app->toast_until;
    (void)snprintf(m->toast, sizeof(m->toast), "%s", app->toast);
    m->trip_count = app->trip_count;
    if (app->trip_count > 0U) {
        memcpy(m->trips, app->trip_list, sizeof(app->trip_list[0]) * app->trip_count);
    }
    m->track_count = app->track_count;
    if (app->track_count > 0U) {
        memcpy(m->track_lat, app->track_lat, sizeof(app->track_lat[0]) * app->track_count);
        memcpy(m->track_lon, app->track_lon, sizeof(app->track_lon[0]) * app->track_count);
    }
}

void app_format_status(const app_t *app, char *buf, int cap)
{
    if ((buf == NULL) || (cap <= 0)) {
        return;
    }
    (void)snprintf(buf, (size_t)cap,
                   "st=%s gps=%d spd=%.2f dist=%lu pts=%lu pc=%lu gpsf=%lu fl=%lu",
                   trip_fsm_state_name(app->state), (int)app->gps_state,
                   app->fix.speed_kmh_x100 / 100.0, (unsigned long)app->stats.distance_m,
                   (unsigned long)app->logged_points, (unsigned long)app->pc_frames,
                   (unsigned long)app->gps_frames, (unsigned long)app->flash_errors);
}
