/**
 * @file    bsp_sdram.h
 * @brief   External SDRAM (FMC bank 2) used as the LTDC framebuffer.
 *
 * Baseline: W9825G6KH class 32 MiB, 16-bit, 13 row / 9 column bits, bank 2 at
 * 0xD0000000, SDCLK = HCLK/2. If the fitted device is an 8 MiB IS42S16400J,
 * change SDRAM_ROW_BITS to 12 and SDRAM_SIZE_BYTES to 0x00800000.
 */
#ifndef BSP_SDRAM_H
#define BSP_SDRAM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool sdram_init(void);

/** Write/read/verify test over the first `bytes` of the device. */
bool sdram_selftest(uint32_t bytes);

#ifdef __cplusplus
}
#endif

#endif /* BSP_SDRAM_H */
