/**
 * @file    app_types.h
 * @brief   Shared data types for the bike computer application.
 */
#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_VERSION_MAJOR 1U
#define APP_VERSION_MINOR 0U
#define APP_VERSION_PATCH 0U

#define APP_LATLON_E7 10000000L /* 1e-7 degree fixed point */

/* Input device selection. The course baseline is the EC11 encoder; the two
 * on-board keys (KEY1/KEY2) are a functional fallback while no encoder is
 * available. Both produce the same events for the UI layer. */
#define APP_INPUT_EC11 1
#define APP_INPUT_KEYS 2
#ifndef APP_INPUT_MODE
#define APP_INPUT_MODE APP_INPUT_KEYS
#endif

/* 1: print the raw ALS value every 2 s (bring-up only). */
#ifndef ALS_DEBUG
#define ALS_DEBUG 0
#endif

/* 1: print NMEA parser counters every 2 s (GPS bring-up only). */
#ifndef GPS_DEBUG
#define GPS_DEBUG 0
#endif

/* 1: echo RMC/parse-failure sentences (GPS bring-up only). */
#ifndef GPS_RAW_DEBUG
#define GPS_RAW_DEBUG 0
#endif

/** State of the GNSS sub-system; independent from the trip FSM. */
typedef enum {
    GPS_ST_NO_DATA = 0,  /**< nothing received since boot */
    GPS_ST_INVALID,      /**< sentences arrive but status is 'V' */
    GPS_ST_VALID,        /**< fresh, valid fix */
    GPS_ST_STALE         /**< last valid fix is older than the timeout */
} gps_state_t;

#define GPS_MODE_UNKNOWN 0U
#define GPS_MODE_AUTONOMOUS 1U
#define GPS_MODE_DGPS 2U
#define GPS_MODE_ESTIMATED 3U
#define GPS_MODE_MANUAL 4U
#define GPS_MODE_SIMULATED 5U

/** One position/speed sample decoded from an RMC sentence. */
typedef struct {
    bool     valid;           /**< RMC status field == 'A' */
    uint8_t  mode;            /**< GPS_MODE_* from the mode indicator (optional) */
    int32_t  lat_e7;          /**< latitude  * 1e7, positive north */
    int32_t  lon_e7;          /**< longitude * 1e7, positive east */
    uint16_t speed_kmh_x100;  /**< ground speed in 0.01 km/h */
    uint16_t course_x10;      /**< course over ground in 0.1 degree */
    uint32_t utc;             /**< UTC epoch seconds; 0 when the date is unknown */
    uint32_t tick_ms;         /**< local tick at reception */
} gps_fix_t;

/** Health of the non-GNSS peripherals, refreshed by the drivers. */
typedef struct {
    bool mpu_ok;
    bool dht_ok;
    bool light_ok;
    bool flash_ok;
    bool rtc_ok;
} sensor_health_t;

/** Persisted user configuration (ConfigRecord payload, 12 bytes). */
typedef struct {
    uint8_t  brightness;       /**< 0..100 %                       */
    uint8_t  gps_timeout_s;    /**< 3..30 s stale threshold        */
    uint8_t  log_interval_s;   /**< 1..60 s track point period     */
    uint8_t  speed_unit;       /**< 0 km/h, 1 mph                  */
    uint8_t  crash_sensitivity;/**< 1 low, 2 medium, 3 high        */
    uint8_t  flags;            /**< bit0 beep, bit1 auto-pause     */
    uint16_t reserved;
} app_config_t;

/** Fill a configuration with the documented factory defaults. */
void app_config_defaults(app_config_t *cfg);

/** Clamp every field into its supported range. */
void app_config_sanitize(app_config_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* APP_TYPES_H */
