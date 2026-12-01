#include "util_crc.h"

uint16_t crc16_ccitt_false_update(uint16_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    while (len-- != 0U) {
        uint8_t i;

        crc ^= (uint16_t)((uint16_t)(*p++) << 8);
        for (i = 0U; i < 8U; i++) {
            if ((crc & 0x8000U) != 0U) {
                crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021U);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

uint16_t crc16_ccitt_false(const void *data, size_t len)
{
    return crc16_ccitt_false_update(0xFFFFU, data, len);
}
