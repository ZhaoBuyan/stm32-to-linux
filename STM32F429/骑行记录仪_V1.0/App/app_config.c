#include "app_types.h"

#include <stddef.h>

void app_config_defaults(app_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    cfg->brightness = 80U;
    cfg->gps_timeout_s = 5U;
    cfg->log_interval_s = 1U;
    cfg->speed_unit = 0U;
    cfg->crash_sensitivity = 2U;
    cfg->flags = 0x01U;
    cfg->reserved = 0U;
}

void app_config_sanitize(app_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    if (cfg->brightness > 100U) {
        cfg->brightness = 100U;
    }
    if ((cfg->gps_timeout_s < 3U) || (cfg->gps_timeout_s > 30U)) {
        cfg->gps_timeout_s = 5U;
    }
    if ((cfg->log_interval_s < 1U) || (cfg->log_interval_s > 60U)) {
        cfg->log_interval_s = 1U;
    }
    if (cfg->speed_unit > 1U) {
        cfg->speed_unit = 0U;
    }
    if ((cfg->crash_sensitivity < 1U) || (cfg->crash_sensitivity > 3U)) {
        cfg->crash_sensitivity = 2U;
    }
    cfg->reserved = 0U;
}
