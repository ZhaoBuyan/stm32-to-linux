/**
 * @file    ui.h
 * @brief   Three required pages (dashboard / history / settings) plus the
 *          track page, rendered into an RGB565 framebuffer.
 */
#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"
#include "trip_fsm.h"
#include "trip_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_PAGE_DASHBOARD 0U
#define UI_PAGE_HISTORY 1U
#define UI_PAGE_TRACK 2U
#define UI_PAGE_SETTINGS 3U
#define UI_PAGE_COUNT 4U

#define UI_TRACK_MAX 160U
#define UI_HISTORY_ROWS 4U
#define UI_SETTINGS_ITEMS 7U

typedef struct {
    app_state_t state;
    gps_state_t gps_state;
    uint8_t  page;
    uint8_t  menu_index;

    uint16_t speed_kmh_x100;
    uint16_t avg_speed_kmh_x100;
    uint16_t max_speed_kmh_x100;
    uint16_t avg_pace_s;
    uint32_t distance_m;
    uint32_t active_s;
    uint32_t utc;
    bool     utc_valid;

    int16_t  temp_x10;
    uint8_t  humidity;
    uint8_t  light_pct;
    bool     env_valid;

    int16_t  pitch_x10;
    int16_t  roll_x10;
    bool     mpu_ok;

    bool     crash_pending;
    uint16_t crash_peak_g_x10;
    uint8_t  crash_count;

    bool     flash_ok;
    bool     flash_full;

    uint8_t     trip_count;
    trip_info_t trips[UI_HISTORY_ROWS];

    uint8_t track_count;
    int32_t track_lat[UI_TRACK_MAX];
    int32_t track_lon[UI_TRACK_MAX];

    const app_config_t *cfg;
    const char *input_hint; /**< footer hint, NULL = encoder wording */
    uint32_t now_ms;
    char     toast[48];
    uint32_t toast_until_ms;
} ui_model_t;

/** Render the currently selected page and overlays. */
void ui_render(const ui_model_t *m, uint16_t *fb, int width, int height);

const char *ui_state_text(app_state_t st);
const char *ui_gps_text(gps_state_t st);

#ifdef __cplusplus
}
#endif

#endif /* UI_H */
