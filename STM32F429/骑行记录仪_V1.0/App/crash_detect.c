#include "crash_detect.h"

void crash_detect_set_sensitivity(crash_detect_t *cd, uint8_t sensitivity)
{
    if (sensitivity < 1U) {
        sensitivity = 1U;
    }
    if (sensitivity > 3U) {
        sensitivity = 3U;
    }
    cd->sensitivity = sensitivity;
    /* 1 = low sensitivity (needs a harder hit), 3 = high sensitivity */
    cd->threshold_mg = (sensitivity == 1U) ? 2800U : ((sensitivity == 2U) ? 2200U : 1700U);
}

void crash_detect_init(crash_detect_t *cd, uint8_t sensitivity)
{
    cd->over_count = 0U;
    cd->needed = 2U;
    cd->candidate = false;
    cd->peak_g_x10 = 0U;
    cd->last_event_ms = 0U;
    cd->candidates = 0U;
    crash_detect_set_sensitivity(cd, sensitivity);
}

bool crash_detect_update(crash_detect_t *cd, const motion_sample_t *sample,
                         uint32_t now_ms, uint16_t *peak_g_x10)
{
    bool raised = false;

    if ((cd == NULL) || (sample == NULL)) {
        return false;
    }
    if (sample->magnitude_mg > cd->threshold_mg) {
        if (cd->over_count < 255U) {
            cd->over_count++;
        }
        if (sample->magnitude_mg > cd->peak_g_x10) {
            cd->peak_g_x10 = (uint16_t)(sample->magnitude_mg / 100U);
        }
    } else if (!cd->candidate) {
        cd->over_count = 0U;
    }

    if (!cd->candidate && (cd->over_count >= cd->needed)) {
        if ((cd->last_event_ms == 0U) || ((uint32_t)(now_ms - cd->last_event_ms) > 15000U)) {
            cd->candidate = true;
            cd->last_event_ms = now_ms;
            cd->candidates++;
            raised = true;
            if (peak_g_x10 != NULL) {
                *peak_g_x10 = cd->peak_g_x10;
            }
        }
    }
    return raised;
}

void crash_detect_clear(crash_detect_t *cd)
{
    cd->candidate = false;
    cd->over_count = 0U;
    cd->peak_g_x10 = 0U;
}

bool crash_detect_is_candidate(const crash_detect_t *cd)
{
    return cd->candidate;
}
