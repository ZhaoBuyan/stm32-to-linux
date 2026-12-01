/**
 * @file    util_crc.h
 * @brief   CRC helpers shared by the storage layer and the PC protocol.
 */
#ifndef UTIL_CRC_H
#define UTIL_CRC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final xor. */
uint16_t crc16_ccitt_false(const void *data, size_t len);

/** Incremental variant, feed bytes in chunks. */
uint16_t crc16_ccitt_false_update(uint16_t crc, const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* UTIL_CRC_H */
