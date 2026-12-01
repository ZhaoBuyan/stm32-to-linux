/**
 * @file    light.h
 * @brief   Ambient light: on-board AP3216C first, external ADC module fallback.
 *
 * The V2 base board has an AP3216C on I2C1; if it does not answer, the driver
 * falls back to a 12-bit ADC channel (external photoresistor on PA4). The
 * percentage is a relative indication, never a calibrated lux value.
 */
#ifndef LIGHT_H
#define LIGHT_H

#include <stdbool.h>
#include <stdint.h>

#include "ap3216c.h"
#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const platform_t *plat;
    uint8_t  channel;
    uint16_t raw;
    uint8_t  percent;
    uint8_t  level; /**< 0 dark .. 4 bright */
    bool     valid;
    bool     use_als;
    uint32_t errors;
    ap3216c_t als;
} light_t;

void light_init(light_t *l, const platform_t *plat, uint8_t adc_channel);

/** One sample: AP3216C if present, otherwise the ADC channel. */
bool light_read(light_t *l);

/** Map a raw 12-bit ADC sample to percent and level (fallback path). */
void light_from_raw(light_t *l, uint16_t raw);

/** Map a 16-bit AP3216C ALS sample to percent and level. */
void light_from_als(light_t *l, uint16_t als);

#ifdef __cplusplus
}
#endif

#endif /* LIGHT_H */
