#include "light.h"

static void set_level(light_t *l, uint32_t pct)
{
    l->percent = (uint8_t)pct;
    if (pct < 10U) {
        l->level = 0U;
    } else if (pct < 30U) {
        l->level = 1U;
    } else if (pct < 55U) {
        l->level = 2U;
    } else if (pct < 80U) {
        l->level = 3U;
    } else {
        l->level = 4U;
    }
    l->valid = true;
}

void light_init(light_t *l, const platform_t *plat, uint8_t adc_channel)
{
    l->plat = plat;
    l->channel = adc_channel;
    l->raw = 0U;
    l->percent = 0U;
    l->level = 0U;
    l->valid = false;
    l->errors = 0U;
    l->use_als = ap3216c_begin(&l->als, plat);
}

void light_from_raw(light_t *l, uint16_t raw)
{
    uint32_t pct;

    l->raw = raw;
    pct = ((uint32_t)raw * 100U) / 4095U;
    if (pct > 100U) {
        pct = 100U;
    }
    set_level(l, pct);
}

void light_from_als(light_t *l, uint16_t als)
{
    uint32_t pct;

    l->raw = als;
    /* This board's AP3216C sits behind the LCD, so its ALS count stays in the
     * 0..200 range (1 = covered, ~80 = room light). Map that practical range
     * to 0..100 % instead of the full 16-bit span; values above 200 saturate. */
    if (als >= 200U) {
        pct = 100U;
    } else {
        pct = ((uint32_t)als * 100U) / 200U;
    }
    set_level(l, pct);
}

bool light_read(light_t *l)
{
    if (l == NULL) {
        return false;
    }
    if (l->use_als) {
        if (ap3216c_read(&l->als)) {
            light_from_als(l, l->als.als);
            return true;
        }
        l->use_als = false; /* sensor lost: fall back to ADC */
    }
    if (l->plat->adc_read_raw == NULL) {
        return false;
    }
    {
        uint32_t sum = 0U;
        uint8_t i;

        for (i = 0U; i < 8U; i++) {
            uint16_t raw = 0U;

            if (!l->plat->adc_read_raw(l->channel, &raw)) {
                l->errors++;
                return false;
            }
            if (raw > 4095U) {
                raw = 4095U;
            }
            sum += raw;
        }
        light_from_raw(l, (uint16_t)(sum / 8U));
    }
    return true;
}
