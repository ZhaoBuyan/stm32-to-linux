/**
 * @file    w25qxx.h
 * @brief   Winbond W25Q256JV driver, 3-byte addressing, low 16 MiB only.
 *
 * Hardware baseline: SPI5 on PF6(CS) / PF7(SCK) / PF8(MISO) / PF9(MOSI).
 * The chip is 32 MiB; the course baseline deliberately restricts all accesses
 * to the low 16 MiB so a 24-bit address can never alias another region.
 */
#ifndef W25QXX_H
#define W25QXX_H

#include <stdbool.h>
#include <stdint.h>

#include "flash_if.h"
#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define W25Q_MAGIC_ID 0xEF4019U
#define W25Q_LOW16M 0x01000000UL

typedef struct {
    const platform_t *plat;
    uint32_t jedec_id;
    uint32_t error_count;
    bool     ready;
} w25qxx_t;

bool w25qxx_init(w25qxx_t *dev, const platform_t *plat);
bool w25qxx_read_jedec_id(w25qxx_t *dev, uint32_t *id);

bool w25qxx_read(w25qxx_t *dev, uint32_t addr, void *buf, uint32_t len);
bool w25qxx_page_program(w25qxx_t *dev, uint32_t addr, const void *buf, uint32_t len);
bool w25qxx_erase_sector(w25qxx_t *dev, uint32_t addr);
bool w25qxx_erase_block64k(w25qxx_t *dev, uint32_t addr);

/** Fill a flash_if_t that forwards to this device (capacity = 16 MiB). */
void w25qxx_bind(w25qxx_t *dev, flash_if_t *out);

#ifdef __cplusplus
}
#endif

#endif /* W25QXX_H */
