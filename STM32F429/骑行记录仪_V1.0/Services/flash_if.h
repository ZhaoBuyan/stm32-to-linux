/**
 * @file    flash_if.h
 * @brief   Minimal NOR flash interface used by the storage services.
 *
 * The W25Q256 driver and the RAM emulator used by the host tests both
 * implement this interface, so trip logging can be tested without hardware.
 * Semantics: program() may only clear bits, erase_sector() restores 0xFF.
 */
#ifndef FLASH_IF_H
#define FLASH_IF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLASH_SECTOR_SIZE 4096U
#define FLASH_PAGE_SIZE 256U

typedef struct {
    void     *ctx;
    uint32_t  capacity;
    bool (*read)(void *ctx, uint32_t addr, void *buf, uint32_t len);
    /** Program may span pages; the implementation splits internally. */
    bool (*program)(void *ctx, uint32_t addr, const void *buf, uint32_t len);
    bool (*erase_sector)(void *ctx, uint32_t addr);
    bool (*erase_block)(void *ctx, uint32_t addr); /**< 64 KiB, may be NULL */
} flash_if_t;

static inline bool flash_read(flash_if_t *f, uint32_t addr, void *buf, uint32_t len)
{
    return (f != NULL) && (f->read != NULL) && f->read(f->ctx, addr, buf, len);
}

static inline bool flash_program(flash_if_t *f, uint32_t addr, const void *buf, uint32_t len)
{
    return (f != NULL) && (f->program != NULL) && f->program(f->ctx, addr, buf, len);
}

static inline bool flash_erase_sector(flash_if_t *f, uint32_t addr)
{
    return (f != NULL) && (f->erase_sector != NULL) && f->erase_sector(f->ctx, addr);
}

#ifdef __cplusplus
}
#endif

#endif /* FLASH_IF_H */
