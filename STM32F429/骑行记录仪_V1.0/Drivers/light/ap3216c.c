#include "ap3216c.h"

#define REG_SYSTEM 0x00U
#define REG_IR_LOW 0x0AU
#define REG_ALS_LOW 0x0CU
#define REG_PS_LOW 0x0EU

#define MODE_ALS_PS_IR 0x03U

#define I2C_TIMEOUT_MS 20U

static bool write_reg(ap3216c_t *dev, uint8_t reg, uint8_t value)
{
    uint8_t buf[2];

    buf[0] = reg;
    buf[1] = value;
    if (!dev->plat->i2c_write(dev->addr, buf, 2U, I2C_TIMEOUT_MS)) {
        dev->errors++;
        return false;
    }
    return true;
}

static bool read_regs(ap3216c_t *dev, uint8_t reg, uint8_t *buf, uint16_t len)
{
    if (!dev->plat->i2c_read(dev->addr, reg, buf, len, I2C_TIMEOUT_MS)) {
        dev->errors++;
        dev->present = false;
        return false;
    }
    return true;
}

bool ap3216c_begin(ap3216c_t *dev, const platform_t *plat)
{
    uint8_t probe[2] = {0U, 0U};

    dev->plat = plat;
    dev->addr = AP3216C_ADDR;
    dev->als = 0U;
    dev->ps = 0U;
    dev->errors = 0U;
    dev->present = false;

    if (!write_reg(dev, REG_SYSTEM, MODE_ALS_PS_IR)) {
        return false;
    }
    plat->delay_ms(120U);
    /* The SYSTEM register is not readable on every batch; a readable ALS byte
     * is the real probe. */
    if (!read_regs(dev, REG_ALS_LOW, probe, 2U)) {
        return false;
    }
    dev->present = true;
    return true;
}

bool ap3216c_read(ap3216c_t *dev)
{
    uint8_t buf[4];

    if ((dev == NULL) || !dev->present) {
        return false;
    }
    if (!write_reg(dev, REG_SYSTEM, MODE_ALS_PS_IR)) {
        dev->present = false;
        return false;
    }
    dev->plat->delay_ms(120U);
    if (!read_regs(dev, REG_ALS_LOW, buf, 4U)) {
        return false;
    }
    dev->als = (uint16_t)(((uint16_t)buf[1] << 8) | buf[0]);
    dev->ps = (uint16_t)(((uint16_t)buf[3] << 8) | buf[2]);
    return true;
}
