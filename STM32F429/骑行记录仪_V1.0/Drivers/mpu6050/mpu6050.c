#include "mpu6050.h"

#include <math.h>
#include <string.h>

/* Register map (only the registers used here). */
#define REG_SMPLRT_DIV 0x19U
#define REG_CONFIG 0x1AU
#define REG_GYRO_CONFIG 0x1BU
#define REG_ACCEL_CONFIG 0x1CU
#define REG_ACCEL_XOUT_H 0x3BU
#define REG_PWR_MGMT_1 0x6BU
#define REG_PWR_MGMT_2 0x6CU

#define I2C_TIMEOUT_MS 20U

static bool write_reg(mpu6050_t *m, uint8_t reg, uint8_t value)
{
    uint8_t buf[2];

    buf[0] = reg;
    buf[1] = value;
    if (!m->plat->i2c_write(m->addr, buf, 2U, I2C_TIMEOUT_MS)) {
        m->errors++;
        return false;
    }
    return true;
}

static bool read_regs(mpu6050_t *m, uint8_t reg, uint8_t *buf, uint16_t len)
{
    if (!m->plat->i2c_read(m->addr, reg, buf, len, I2C_TIMEOUT_MS)) {
        m->errors++;
        m->present = false;
        return false;
    }
    return true;
}

bool mpu6050_present(const mpu6050_t *m)
{
    return m->present;
}

bool mpu6050_begin(mpu6050_t *m, const platform_t *plat, uint8_t addr)
{
    uint8_t who = 0U;

    memset(m, 0, sizeof(*m));
    m->plat = plat;
    m->addr = addr;
    if (read_regs(m, MPU6050_WHO_AM_I, &who, 1U) && (who == MPU6050_WHO_AM_I_VALUE)) {
        m->present = true;
    } else {
        return false;
    }
    /* Reset, wake up, PLL with X gyro reference. */
    (void)write_reg(m, REG_PWR_MGMT_1, 0x80U);
    plat->delay_ms(50U);
    if (!write_reg(m, REG_PWR_MGMT_1, 0x01U)) {
        return false;
    }
    plat->delay_ms(10U);
    /* DLPF 44 Hz, 1 kHz internal sample rate -> 50 Hz with divider 19. */
    if (!write_reg(m, REG_CONFIG, 0x03U)) {
        return false;
    }
    if (!write_reg(m, REG_SMPLRT_DIV, 19U)) {
        return false;
    }
    /* Gyro +-500 dps (65.5 LSB/dps), accel +-4 g (8192 LSB/g). */
    if (!write_reg(m, REG_GYRO_CONFIG, 0x08U)) {
        return false;
    }
    if (!write_reg(m, REG_ACCEL_CONFIG, 0x08U)) {
        return false;
    }
    m->present = true;
    return true;
}

bool mpu6050_read(mpu6050_t *m, motion_sample_t *out, uint32_t now_ms)
{
    uint8_t raw[14];
    int16_t ax;
    int16_t ay;
    int16_t az;
    int16_t gx;
    int16_t gy;
    int16_t gz;
    float dt;
    float acc_pitch;
    float acc_roll;

    if ((m == NULL) || (out == NULL) || !m->present) {
        return false;
    }
    if (!read_regs(m, REG_ACCEL_XOUT_H, raw, 14U)) {
        return false;
    }
    ax = (int16_t)(((uint16_t)raw[0] << 8) | raw[1]);
    ay = (int16_t)(((uint16_t)raw[2] << 8) | raw[3]);
    az = (int16_t)(((uint16_t)raw[4] << 8) | raw[5]);
    gx = (int16_t)(((uint16_t)raw[8] << 8) | raw[9]);
    gy = (int16_t)(((uint16_t)raw[10] << 8) | raw[11]);
    gz = (int16_t)(((uint16_t)raw[12] << 8) | raw[13]);

    /* 8192 LSB/g -> mg; 65.5 LSB/dps -> 0.1 dps */
    out->ax_mg = (int16_t)(((int32_t)ax * 1000) / 8192);
    out->ay_mg = (int16_t)(((int32_t)ay * 1000) / 8192);
    out->az_mg = (int16_t)(((int32_t)az * 1000) / 8192);
    out->gx_dps10 = (int16_t)(((int32_t)gx * 10) / 66);
    out->gy_dps10 = (int16_t)(((int32_t)gy * 10) / 66);
    out->gz_dps10 = (int16_t)(((int32_t)gz * 10) / 66);

    out->ax_mg = (int16_t)(out->ax_mg - m->accel_bias_mg[0]);
    out->ay_mg = (int16_t)(out->ay_mg - m->accel_bias_mg[1]);
    out->az_mg = (int16_t)(out->az_mg - m->accel_bias_mg[2]);

    {
        int32_t axl = out->ax_mg;
        int32_t ayl = out->ay_mg;
        int32_t azl = out->az_mg;
        uint32_t mag = (uint32_t)sqrtf((float)(axl * axl + ayl * ayl + azl * azl));

        out->magnitude_mg = (uint16_t)(mag > 65535U ? 65535U : mag);
    }

    dt = ((uint32_t)(now_ms - m->last_update_ms) > 200U)
             ? 0.02f
             : (float)(now_ms - m->last_update_ms) / 1000.0f;
    if (dt <= 0.0f) {
        dt = 0.02f;
    }
    m->last_update_ms = now_ms;

    acc_pitch = atan2f(-(float)out->ax_mg,
                       sqrtf((float)(out->ay_mg * out->ay_mg + out->az_mg * out->az_mg)));
    acc_roll = atan2f((float)out->ay_mg, (float)out->az_mg);

    m->pitch_x10 = (int16_t)(0.98f * ((float)m->pitch_x10 + (float)out->gy_dps10 * 0.1f * dt) +
                             0.02f * (acc_pitch * 57.29578f * 10.0f));
    m->roll_x10 = (int16_t)(0.98f * ((float)m->roll_x10 + (float)out->gx_dps10 * 0.1f * dt) +
                            0.02f * (acc_roll * 57.29578f * 10.0f));
    out->pitch_x10 = m->pitch_x10;
    out->roll_x10 = m->roll_x10;
    m->samples++;
    return true;
}

bool mpu6050_calibrate(mpu6050_t *m, uint16_t samples)
{
    int32_t ax = 0;
    int32_t ay = 0;
    int32_t az = 0;
    int32_t gx = 0;
    int32_t gy = 0;
    int32_t gz = 0;
    uint16_t i;

    if ((m == NULL) || !m->present || (samples < 16U)) {
        return false;
    }
    for (i = 0U; i < samples; i++) {
        uint8_t raw[14];
        int16_t v;

        if (!read_regs(m, REG_ACCEL_XOUT_H, raw, 14U)) {
            return false;
        }
        v = (int16_t)(((uint16_t)raw[0] << 8) | raw[1]);
        ax += ((int32_t)v * 1000) / 8192;
        v = (int16_t)(((uint16_t)raw[2] << 8) | raw[3]);
        ay += ((int32_t)v * 1000) / 8192;
        v = (int16_t)(((uint16_t)raw[4] << 8) | raw[5]);
        az += ((int32_t)v * 1000) / 8192;
        v = (int16_t)(((uint16_t)raw[8] << 8) | raw[9]);
        gx += ((int32_t)v * 10) / 66;
        v = (int16_t)(((uint16_t)raw[10] << 8) | raw[11]);
        gy += ((int32_t)v * 10) / 66;
        v = (int16_t)(((uint16_t)raw[12] << 8) | raw[13]);
        gz += ((int32_t)v * 10) / 66;
        m->plat->delay_ms(10U);
    }
    m->accel_bias_mg[0] = (int16_t)(ax / (int32_t)samples);
    m->accel_bias_mg[1] = (int16_t)(ay / (int32_t)samples);
    m->accel_bias_mg[2] = (int16_t)((az / (int32_t)samples) - 1000);
    m->gyro_bias_dps10[0] = (int16_t)(gx / (int32_t)samples);
    m->gyro_bias_dps10[1] = (int16_t)(gy / (int32_t)samples);
    m->gyro_bias_dps10[2] = (int16_t)(gz / (int32_t)samples);
    return true;
}
