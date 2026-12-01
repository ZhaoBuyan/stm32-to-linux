/**
 * @file    bytes.h
 * @brief   Little-endian record serialisation helpers.
 *
 * Records are written field by field instead of memcpy()-ing a struct, so
 * compiler padding and host endianness can never change the on-flash format.
 */
#ifndef BYTES_H
#define BYTES_H

#include <stdint.h>

static inline void wr_u8(uint8_t *p, uint8_t v)
{
    p[0] = v;
}

static inline uint8_t rd_u8(const uint8_t *p)
{
    return p[0];
}

static inline void wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8);
}

static inline uint16_t rd_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline void wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static inline uint32_t rd_u32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void wr_i32(uint8_t *p, int32_t v)
{
    wr_u32(p, (uint32_t)v);
}

static inline int32_t rd_i32(const uint8_t *p)
{
    return (int32_t)rd_u32(p);
}

#endif /* BYTES_H */
