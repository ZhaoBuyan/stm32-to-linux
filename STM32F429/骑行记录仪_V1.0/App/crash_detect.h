/**
 * @file    crash_detect.h
 * @brief   Impact candidate detection from the six-axis sample.
 *
 * This is a course prototype "event candidate" detector, not a medical or
 * safety device: a confirmed event is only logged after the rider confirms it
 * on the LCD (or it is dismissed as a false alarm).
 */
#ifndef CRASH_DETECT_H
#define CRASH_DETECT_H

#include <stdbool.h>
#include <stdint.h>

#include "mpu6050.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CRASH_AUTO_CLEAR_MS 30000U

typedef struct {
    uint8_t  sensitivity; /**< 1 low, 2 medium, 3 high */
    uint8_t  over_count;
    uint8_t  needed;
    bool     candidate;
    uint16_t peak_g_x10;
    uint32_t last_event_ms;
    uint16_t threshold_mg;
    uint32_t candidates;
} crash_detect_t;

void crash_detect_init(crash_detect_t *cd, uint8_t sensitivity);
void crash_detect_set_sensitivity(crash_detect_t *cd, uint8_t sensitivity);

/**
 * @param peak_g_x10 filled with the peak magnitude (0.1 g) when a new candidate
 *        is raised by this call
 * @return true when a new candidate starts here
 */
bool crash_detect_update(crash_detect_t *cd, const motion_sample_t *sample,
                         uint32_t now_ms, uint16_t *peak_g_x10);

void crash_detect_clear(crash_detect_t *cd);
bool crash_detect_is_candidate(const crash_detect_t *cd);

#ifdef __cplusplus
}
#endif

#endif /* CRASH_DETECT_H */
