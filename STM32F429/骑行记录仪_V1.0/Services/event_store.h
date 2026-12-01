/**
 * @file    event_store.h
 * @brief   Small event log (crash candidates etc.) in one 4 KiB sector.
 */
#ifndef EVENT_STORE_H
#define EVENT_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_if.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EVENT_BASE_ADDR 0x0000F000UL
#define EVENT_RECORD_SIZE 16U
#define EVENT_CAPACITY 256U

typedef enum {
    EVENT_TYPE_CRASH = 1,
    EVENT_TYPE_SENSOR_FAULT = 2,
    EVENT_TYPE_FLASH_FAULT = 3,
    EVENT_TYPE_STORAGE_FULL = 4
} event_code_t;

typedef struct {
    uint8_t  type;
    uint8_t  severity; /**< 1 info, 2 warning, 3 critical */
    uint16_t value;    /**< peak acceleration in 0.1 g for crash events */
    uint32_t utc;
} event_record_t;

/** Scan the sector and return the number of valid records (oldest first). */
uint8_t event_store_count(flash_if_t *flash);

bool event_store_append(flash_if_t *flash, uint8_t type, uint8_t severity,
                        uint16_t value, uint32_t utc);

/** Copy up to max records, newest first. */
uint8_t event_store_list(flash_if_t *flash, event_record_t *out, uint8_t max);

#ifdef __cplusplus
}
#endif

#endif /* EVENT_STORE_H */
