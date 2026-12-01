#include "flash_ram.h"

#include <stdlib.h>
#include <string.h>

static bool ram_read(void *ctx, uint32_t addr, void *buf, uint32_t len)
{
    flash_ram_t *f = (flash_ram_t *)ctx;

    if ((f == NULL) || (buf == NULL) || (addr > f->capacity) || (len > (f->capacity - addr))) {
        return false;
    }
    memcpy(buf, &f->mem[addr], len);
    return true;
}

static bool ram_program(void *ctx, uint32_t addr, const void *buf, uint32_t len)
{
    flash_ram_t *f = (flash_ram_t *)ctx;
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t i;

    if (f->write_protect != 0U) {
        return false;
    }
    if ((f == NULL) || (p == NULL) || (len == 0U) || (addr > f->capacity) ||
        (len > (f->capacity - addr))) {
        return false;
    }
    if ((addr / FLASH_PAGE_SIZE) != ((addr + len - 1U) / FLASH_PAGE_SIZE)) {
        f->page_violations++; /* the real chip would wrap inside the page */
        return false;
    }
    for (i = 0U; i < len; i++) {
        if ((f->mem[addr + i] & p[i]) != p[i]) {
            /* programming a 0 back to 1 requires an erase */
            return false;
        }
        f->mem[addr + i] &= p[i];
    }
    f->program_ops++;
    return true;
}

static bool ram_erase(void *ctx, uint32_t addr)
{
    flash_ram_t *f = (flash_ram_t *)ctx;

    if (f->write_protect != 0U) {
        return false;
    }
    addr &= ~(FLASH_SECTOR_SIZE - 1U);
    if ((addr > f->capacity) || ((addr + FLASH_SECTOR_SIZE) > f->capacity)) {
        return false;
    }
    memset(&f->mem[addr], 0xFF, FLASH_SECTOR_SIZE);
    f->erase_ops++;
    return true;
}

bool flash_ram_init(flash_ram_t *f, uint32_t capacity)
{
    memset(f, 0, sizeof(*f));
    f->mem = (uint8_t *)malloc(capacity);
    if (f->mem == NULL) {
        return false;
    }
    memset(f->mem, 0xFF, capacity);
    f->capacity = capacity;
    return true;
}

void flash_ram_free(flash_ram_t *f)
{
    free(f->mem);
    f->mem = NULL;
}

void flash_ram_bind(flash_ram_t *f, flash_if_t *out)
{
    out->ctx = f;
    out->capacity = f->capacity;
    out->read = ram_read;
    out->program = ram_program;
    out->erase_sector = ram_erase;
    out->erase_block = NULL;
}

void flash_ram_fill(flash_ram_t *f, uint8_t value)
{
    memset(f->mem, value, f->capacity);
}
