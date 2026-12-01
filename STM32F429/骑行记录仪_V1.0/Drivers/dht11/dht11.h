/**
 * @file    dht11.h
 * @brief   DHT11 temperature / humidity, single-wire bit-banged protocol.
 *
 * The sensor needs ~1 s between reads; the caller schedules one read every 2 s.
 * Failure is reported through dht11_t.valid, never by stale values silently
 * being displayed as fresh.
 */
#ifndef DHT11_H
#define DHT11_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const platform_t *plat;
    int16_t  temp_x10;
    uint8_t  humidity;
    uint32_t last_read_ms;
    uint32_t ok_count;
    uint32_t error_count;
    bool     valid;
} dht11_t;

void dht11_init(dht11_t *d, const platform_t *plat);

/** Perform one blocking read (~25 ms). Call at most every 2 s. */
bool dht11_read(dht11_t *d, uint32_t now_ms);

/** Decode the five raw bytes (checksum included); exposed for unit tests. */
bool dht11_decode(const uint8_t data[5], int16_t *temp_x10, uint8_t *humidity);

#ifdef __cplusplus
}
#endif

#endif /* DHT11_H */
