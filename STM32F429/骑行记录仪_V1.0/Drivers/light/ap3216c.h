/**
 * @file    ap3216c.h
 * @brief   On-board ambient light / proximity sensor (AP3216C, I2C 0x1E).
 *
 * The V2 base board carries an AP3216C three-in-one sensor on I2C1 (SCL PB6,
 * SDA PB7). It shares the bus with the MPU6050 (0x68) and the EEPROM (0x50),
 * so every access is a short, single-threaded transfer from the main loop.
 */
#ifndef AP3216C_H
#define AP3216C_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AP3216C_ADDR 0x1EU

typedef struct {
    const platform_t *plat;
    uint8_t  addr;
    bool     present;
    uint16_t als;
    uint16_t ps;
    uint32_t errors;
} ap3216c_t;

bool ap3216c_begin(ap3216c_t *dev, const platform_t *plat);

/** Trigger one ALS+PS conversion and read the result (~120 ms). */
bool ap3216c_read(ap3216c_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* AP3216C_H */
