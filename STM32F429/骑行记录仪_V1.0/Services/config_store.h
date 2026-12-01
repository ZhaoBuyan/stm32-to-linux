/**
 * @file    config_store.h
 * @brief   Power-fail safe configuration in two alternating 4 KiB sectors.
 *
 * A save erases the *other* sector and writes a new record with seq+1, then
 * reads it back. A reset during the erase therefore leaves the previous
 * record intact.
 */
#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"
#include "flash_if.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CONFIG_SLOT_A 0x000000UL
#define CONFIG_SLOT_B 0x001000UL
#define CONFIG_RECORD_SIZE 32U

typedef struct {
    app_config_t cfg;
    uint32_t     seq;
    uint8_t      slot;
    bool         valid;
} config_store_t;

void config_store_init(config_store_t *cs);

/** Load the newest valid slot; falls back to factory defaults. */
bool config_store_load(flash_if_t *flash, config_store_t *cs);

/** Persist to the alternate slot and verify the read-back. */
bool config_store_save(flash_if_t *flash, config_store_t *cs, const app_config_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_STORE_H */
