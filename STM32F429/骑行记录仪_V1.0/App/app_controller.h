/**
 * @file    app_controller.h
 * @brief   Application composition: GNSS + sensors + FSM + storage + PC + UI.
 *
 * The controller owns every service instance. It is hardware independent: all
 * side effects go through platform_t and flash_if_t, which is what makes the
 * end-to-end test in Tests/unit/test_app.c possible on a PC.
 */
#ifndef APP_CONTROLLER_H
#define APP_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"
#include "config_store.h"
#include "crash_detect.h"
#include "dht11.h"
#include "ec11.h"
#include "event_queue.h"
#include "flash_if.h"
#include "light.h"
#include "mpu6050.h"
#include "nmea.h"
#include "platform.h"
#include "protocol.h"
#include "scheduler.h"
#include "trip_fsm.h"
#include "trip_stats.h"
#include "trip_store.h"
#include "ui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_TRACK_POINTS 160U
#define APP_HISTORY_ROWS 4U

/** Debounced state of one on-board key (fallback when no encoder is fitted). */
typedef struct {
    uint8_t  stable;
    uint32_t change_ms;
    uint32_t press_ms;
    bool     pressed;
    bool     long_fired;
} app_key_t;

typedef struct {
    app_state_t   state;

    const platform_t *plat;
    flash_if_t       *flash;

    nmea_parser_t  nmea;
    proto_parser_t proto;
    config_store_t cfg_store;
    trip_store_t   trips;
    trip_fsm_t     fsm;
    trip_stats_t   stats;
    scheduler_t    sched;
    event_queue_t  events;
    ec11_t         ec11;
    app_key_t      key1;
    app_key_t      key2;
    mpu6050_t      mpu;
    dht11_t        dht;
    light_t        light;
    crash_detect_t crash;

    app_config_t cfg;
    gps_fix_t    fix;
    gps_state_t  gps_state;
    sensor_health_t health;

    uint32_t last_fix_ms;
    uint32_t last_gps_byte_ms;
    uint32_t rtc_sync_ms;

    uint32_t trip_id;
    int8_t   trip_slot;
    uint32_t trip_start_ms;
    uint32_t last_log_ms;
    uint32_t last_logged_utc;
    uint32_t last_light_ms;
    uint32_t als_dbg_ms;
    uint32_t gps_dbg_ms;
    uint32_t logged_points;
    bool     log_degraded;
    bool     log_full;

    int32_t  track_lat[APP_TRACK_POINTS];
    int32_t  track_lon[APP_TRACK_POINTS];
    uint8_t  track_count;

    uint8_t  page;
    uint8_t  menu_index;
    uint8_t  trip_count;
    trip_info_t trip_list[APP_HISTORY_ROWS];

    bool     crash_pending;
    uint16_t crash_peak_g_x10;
    uint32_t crash_pending_ms;
    uint16_t crash_count;
    uint8_t  crash_choice; /* 0 confirm, 1 false alarm */

    char     toast[48];
    uint32_t toast_until;

    uint32_t gps_frames;
    uint32_t gps_bad;
    uint32_t pc_frames;
    uint32_t pc_errors;
    uint32_t flash_errors;
} app_t;

void app_init(app_t *app, const platform_t *plat, flash_if_t *flash);

/** Main loop body: call as fast as possible. */
void app_poll(app_t *app, uint32_t now_ms);

/** Feed raw GNSS bytes (from the UART DMA ring buffer). */
void app_feed_gps(app_t *app, const uint8_t *data, uint16_t len, uint32_t now_ms);

/** Feed raw PC protocol bytes. */
void app_feed_pc(app_t *app, const uint8_t *data, uint16_t len, uint32_t now_ms);

/** Handle one encoder event. */
void app_on_ec11(app_t *app, ec11_event_t ev, uint32_t now_ms);

/** Fill the UI snapshot. */
void app_compose_ui(const app_t *app, ui_model_t *m, uint32_t now_ms);

/** Human readable one-line status, for the debug UART. */
void app_format_status(const app_t *app, char *buf, int cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_CONTROLLER_H */
