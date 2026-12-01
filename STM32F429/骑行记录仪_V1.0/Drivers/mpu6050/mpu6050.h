/**
 * @file    mpu6050.h
 * @brief   MPU6050 accelerometer / gyroscope driver and tilt estimate.
 *
 * I2C1 baseline: PB6 = SCL, PB7 = SDA, 7-bit address 0x68 (AD0 low).
 * The WHO_AM_I check is mandatory: a missing device must be reported, never
 * silently replaced by zero data.
 */
#ifndef MPU6050_H
#define MPU6050_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPU6050_ADDR_DEFAULT 0x68U
#define MPU6050_WHO_AM_I 0x75U
#define MPU6050_WHO_AM_I_VALUE 0x68U

typedef struct {
    int16_t ax_mg;
    int16_t ay_mg;
    int16_t az_mg;
    int16_t gx_dps10;
    int16_t gy_dps10;
    int16_t gz_dps10;
    uint16_t magnitude_mg;
    int16_t  pitch_x10;
    int16_t  roll_x10;
} motion_sample_t;

typedef struct {
    const platform_t *plat;
    uint8_t  addr;
    bool     present;
    int16_t  accel_bias_mg[3];
    int16_t  gyro_bias_dps10[3];
    int16_t  pitch_x10;
    int16_t  roll_x10;
    uint32_t last_update_ms;
    uint32_t errors;
    uint32_t samples;
} mpu6050_t;

bool mpu6050_begin(mpu6050_t *m, const platform_t *plat, uint8_t addr);
bool mpu6050_read(mpu6050_t *m, motion_sample_t *out, uint32_t now_ms);
bool mpu6050_calibrate(mpu6050_t *m, uint16_t samples);
bool mpu6050_present(const mpu6050_t *m);

#ifdef __cplusplus
}
#endif

#endif /* MPU6050_H */
