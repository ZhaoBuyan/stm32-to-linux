/**
 * @file    flash_ram.h
 * @brief   Host-side W25Q256 emulator with real page/sector constraints.
 */
#ifndef FLASH_RAM_H
#define FLASH_RAM_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_if.h"

typedef struct {
    uint8_t *mem;
    uint32_t capacity;
    uint32_t program_ops;
    uint32_t erase_ops;
    uint32_t page_violations;
    uint32_t write_protect; /* when > 0 every program/erase fails */
} flash_ram_t;

bool flash_ram_init(flash_ram_t *f, uint32_t capacity);
void flash_ram_free(flash_ram_t *f);
void flash_ram_bind(flash_ram_t *f, flash_if_t *out);
void flash_ram_fill(flash_ram_t *f, uint8_t value);

#endif /* FLASH_RAM_H */
