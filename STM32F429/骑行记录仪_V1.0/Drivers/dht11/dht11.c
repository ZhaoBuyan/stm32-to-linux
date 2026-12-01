#include "dht11.h"

#define DHT_TIMEOUT_US 120U

static void line_low(const dht11_t *d)
{
    d->plat->gpio_write(PIN_DHT11, false);
}

static void line_release(const dht11_t *d)
{
    d->plat->gpio_write(PIN_DHT11, true);
}

static bool line_read(const dht11_t *d)
{
    return d->plat->gpio_read(PIN_DHT11);
}

/* Wait until the line reaches level, bounded by DHT_TIMEOUT_US. */
static bool wait_level(const dht11_t *d, bool level)
{
    uint32_t n = 0U;

    while (line_read(d) != level) {
        if (n++ > DHT_TIMEOUT_US) {
            return false;
        }
        d->plat->delay_us(1U);
    }
    return true;
}

void dht11_init(dht11_t *d, const platform_t *plat)
{
    d->plat = plat;
    d->temp_x10 = 0;
    d->humidity = 0U;
    d->last_read_ms = 0U;
    d->ok_count = 0U;
    d->error_count = 0U;
    d->valid = false;
}

bool dht11_decode(const uint8_t data[5], int16_t *temp_x10, uint8_t *humidity)
{
    uint8_t sum;

    if ((data == NULL) || (temp_x10 == NULL) || (humidity == NULL)) {
        return false;
    }
    sum = (uint8_t)(data[0] + data[1] + data[2] + data[3]);
    if (sum != data[4]) {
        return false;
    }
    if ((data[0] > 100U) || (data[2] > 60U)) {
        return false; /* outside the DHT11 range */
    }
    *humidity = data[0];
    /* temperature: integer part + sign bit in bit 7 of the decimal byte */
    *temp_x10 = (int16_t)((int16_t)data[2] * 10 + (int16_t)(data[3] & 0x7FU));
    if ((data[3] & 0x80U) != 0U) {
        *temp_x10 = (int16_t)(-*temp_x10);
    }
    return true;
}

bool dht11_read(dht11_t *d, uint32_t now_ms)
{
    uint8_t data[5] = {0U, 0U, 0U, 0U, 0U};
    uint8_t i;
    uint8_t bit;
    bool ok = true;

    if (d == NULL) {
        return false;
    }
    /* Start signal: at least 18 ms low, then release. */
    line_release(d);
    d->plat->delay_us(50U);
    line_low(d);
    d->plat->delay_ms(20U);
    line_release(d);

    /* Response: 80 us low then 80 us high. */
    ok = wait_level(d, false) && wait_level(d, true) && wait_level(d, false);

    for (i = 0U; ok && (i < 5U); i++) {
        uint8_t value = 0U;

        for (bit = 0U; bit < 8U; bit++) {
            /* 50 us low is already done; measure the following high pulse. */
            if (!wait_level(d, true)) {
                ok = false;
                break;
            }
            d->plat->delay_us(40U); /* 0 bit: 26..28 us high, 1 bit: 70 us */
            value <<= 1;
            if (line_read(d)) {
                value |= 1U;
                if (!wait_level(d, false)) {
                    ok = false;
                    break;
                }
            }
        }
        data[i] = value;
    }

    d->last_read_ms = now_ms;
    if (!ok || !dht11_decode(data, &d->temp_x10, &d->humidity)) {
        d->error_count++;
        d->valid = false;
        /* Keep the last value but mark it as stale. */
        return false;
    }
    d->ok_count++;
    d->valid = true;
    return true;
}
