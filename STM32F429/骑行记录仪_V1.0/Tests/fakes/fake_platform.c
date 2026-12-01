#include "fake_platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t *s_fb;
static fake_plat_t *g_fake;

static uint32_t fp_now(void)
{
    return g_fake->now_ms;
}

static void fp_delay_us(uint32_t us)
{
    (void)us;
}

static void fp_delay_ms(uint32_t ms)
{
    g_fake->now_ms += ms;
}

static void fp_uart_tx(const uint8_t *data, uint16_t len)
{
    uint16_t i;

    for (i = 0U; i < len; i++) {
        if (g_fake->uart_len < sizeof(g_fake->uart_tx)) {
            g_fake->uart_tx[g_fake->uart_len++] = data[i];
        }
    }
}

static void fp_log(const char *text)
{
    size_t n = strlen(text);

    if ((g_fake->log_len + n + 2U) < sizeof(g_fake->log_buf)) {
        memcpy(&g_fake->log_buf[g_fake->log_len], text, n);
        g_fake->log_len = (uint16_t)(g_fake->log_len + n);
        g_fake->log_buf[g_fake->log_len++] = '\n';
        g_fake->log_buf[g_fake->log_len] = '\0';
    }
}

static bool fp_i2c_write(uint8_t addr, const uint8_t *data, uint16_t len, uint32_t timeout)
{
    (void)data;
    (void)len;
    (void)timeout;
    if (addr == 0x1EU) {
        return g_fake->als_ack;
    }
    return g_fake->mpu_ack;
}

static bool fp_i2c_read(uint8_t addr, uint8_t reg, uint8_t *data, uint16_t len, uint32_t timeout)
{
    (void)timeout;
    if (addr == 0x1EU) {
        uint16_t v = g_fake->als_value;

        if (!g_fake->als_ack) {
            g_fake->i2c_errors++;
            return false;
        }
        if (reg == 0x00U) {
            data[0] = 0x03U;
            return true;
        }
        if ((reg >= 0x0CU) && ((reg + len) <= 0x10U)) {
            uint8_t tmp[4] = {(uint8_t)(v & 0xFFU), (uint8_t)(v >> 8), 0U, 0U};

            memcpy(data, &tmp[reg - 0x0CU], len);
            return true;
        }
        memset(data, 0, len);
        return true;
    }
    if (!g_fake->mpu_ack) {
        g_fake->i2c_errors++;
        return false;
    }
    if (reg == 0x75U) {
        if (len >= 1U) {
            data[0] = 0x68U;
        }
        return true;
    }
    if ((reg >= 0x3BU) && (reg + len <= 0x49U)) {
        memcpy(data, &g_fake->mpu_raw[reg - 0x3BU], len);
        return true;
    }
    memset(data, 0, len);
    return true;
}

static bool fp_spi(const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    (void)tx;
    if (rx != NULL) {
        memset(rx, 0xFF, len);
    }
    return true;
}

static bool fp_adc(uint8_t channel, uint16_t *raw)
{
    (void)channel;
    *raw = g_fake->adc_raw;
    return true;
}

static void fp_gpio_write(bsp_pin_t pin, bool level)
{
    if (pin < PIN_COUNT) {
        g_fake->pins[pin] = level;
    }
}

static bool fp_gpio_read(bsp_pin_t pin)
{
    if (pin >= PIN_COUNT) {
        return true;
    }
    return g_fake->pins[pin];
}

static uint32_t fp_rtc_get(void)
{
    return g_fake->rtc_epoch;
}

static bool fp_rtc_set(uint32_t epoch)
{
    g_fake->rtc_epoch = epoch;
    return true;
}

static uint16_t *fp_fb(void)
{
    return s_fb;
}

static void fp_present(void)
{
    g_fake->fb_presents++;
}

static void fp_lock(void)
{
    g_fake->critical_depth++;
}

static void fp_unlock(void)
{
    if (g_fake->critical_depth > 0U) {
        g_fake->critical_depth--;
    }
}

void fake_plat_init(fake_plat_t *f)
{
    int i;

    memset(f, 0, sizeof(*f));
    g_fake = f;
    for (i = 0; i < (int)PIN_COUNT; i++) {
        f->pins[i] = true;
    }
    f->mpu_ack = true;
    f->als_ack = true;
    f->als_value = 30000U;
    f->adc_raw = 2000U;
    f->now_ms = 1000U;
    if (s_fb == NULL) {
        s_fb = (uint16_t *)malloc(800U * 480U * sizeof(uint16_t));
    }
    f->fb = s_fb;
}

void fake_set_accel_g(fake_plat_t *f, double ax, double ay, double az)
{
    int16_t v;

    v = (int16_t)lround(ax * 8192.0);
    f->mpu_raw[0] = (uint8_t)(v >> 8);
    f->mpu_raw[1] = (uint8_t)v;
    v = (int16_t)lround(ay * 8192.0);
    f->mpu_raw[2] = (uint8_t)(v >> 8);
    f->mpu_raw[3] = (uint8_t)v;
    v = (int16_t)lround(az * 8192.0);
    f->mpu_raw[4] = (uint8_t)(v >> 8);
    f->mpu_raw[5] = (uint8_t)v;
}

void fake_set_gyro_dps(fake_plat_t *f, double gx, double gy, double gz)
{
    int16_t v;

    v = (int16_t)lround(gx * 65.5);
    f->mpu_raw[8] = (uint8_t)(v >> 8);
    f->mpu_raw[9] = (uint8_t)v;
    v = (int16_t)lround(gy * 65.5);
    f->mpu_raw[10] = (uint8_t)(v >> 8);
    f->mpu_raw[11] = (uint8_t)v;
    v = (int16_t)lround(gz * 65.5);
    f->mpu_raw[12] = (uint8_t)(v >> 8);
    f->mpu_raw[13] = (uint8_t)v;
}

void fake_uart_clear(fake_plat_t *f)
{
    f->uart_len = 0U;
    memset(f->uart_tx, 0, sizeof(f->uart_tx));
}

static const platform_t k_platform = {
    .now_ms = fp_now,
    .delay_us = fp_delay_us,
    .delay_ms = fp_delay_ms,
    .uart_console_tx = fp_uart_tx,
    .log = fp_log,
    .i2c_write = fp_i2c_write,
    .i2c_read = fp_i2c_read,
    .spi_transfer = fp_spi,
    .adc_read_raw = fp_adc,
    .gpio_write = fp_gpio_write,
    .gpio_read = fp_gpio_read,
    .rtc_get_epoch = fp_rtc_get,
    .rtc_set_epoch = fp_rtc_set,
    .lcd_framebuffer = fp_fb,
    .lcd_present = fp_present,
    .enter_critical = fp_lock,
    .exit_critical = fp_unlock,
};

const platform_t *fake_plat_if(fake_plat_t *f)
{
    g_fake = f;
    return &k_platform;
}
