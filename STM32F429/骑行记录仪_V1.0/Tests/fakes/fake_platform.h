/**
 * @file    fake_platform.h
 * @brief   Deterministic PC implementation of platform_t for end-to-end tests.
 */
#ifndef FAKE_PLATFORM_H
#define FAKE_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

typedef struct {
    uint32_t now_ms;
    bool     pins[PIN_COUNT];
    uint16_t adc_raw;
    uint32_t rtc_epoch;
    uint8_t  mpu_raw[14];
    bool     mpu_ack;
    uint16_t als_value;
    bool     als_ack;
    uint8_t  uart_tx[8192];
    uint16_t uart_len;
    uint16_t log_len;
    char     log_buf[4096];
    uint16_t *fb;
    uint32_t fb_presents;
    uint32_t critical_depth;
    uint32_t i2c_errors;
} fake_plat_t;

void fake_plat_init(fake_plat_t *f);
const platform_t *fake_plat_if(fake_plat_t *f);

/** Set the raw MPU6050 sample (8192 LSB/g, 65.5 LSB/dps). */
void fake_set_accel_g(fake_plat_t *f, double ax, double ay, double az);
void fake_set_gyro_dps(fake_plat_t *f, double gx, double gy, double gz);

/** Convenience: drain the captured UART bytes. */
void fake_uart_clear(fake_plat_t *f);

#endif /* FAKE_PLATFORM_H */
