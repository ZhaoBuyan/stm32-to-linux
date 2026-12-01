/**
 * @file    nmea.h
 * @brief   Streaming NMEA 0183 parser for RMC sentences.
 *
 * Design notes:
 *  - feed() is called from the background loop with bytes taken out of the
 *    UART DMA ring buffer; it is never called from an ISR.
 *  - Only RMC is decoded (position, speed, course, UTC). Other sentences are
 *    length/checksum validated and counted, then ignored.
 *  - No floating point and no sscanf: a textual parse must not be able to
 *    overrun a buffer and the M4 has no double precision FPU.
 */
#ifndef NMEA_H
#define NMEA_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NMEA_LINE_MAX 96U
#define NMEA_FIELD_MAX 22U

typedef enum {
    NMEA_EV_NONE = 0,
    NMEA_EV_SENTENCE,     /**< valid checksum, not RMC                  */
    NMEA_EV_RMC,          /**< valid RMC, fix filled                    */
    NMEA_EV_BAD_CHECKSUM, /**< XOR mismatch                             */
    NMEA_EV_BAD_FORMAT,   /**< structurally invalid sentence            */
    NMEA_EV_OVERFLOW      /**< line longer than NMEA_LINE_MAX           */
} nmea_event_t;

typedef enum {
    NMEA_OK = 0,        /**< RMC parsed (status may still be 'V')      */
    NMEA_NOT_RMC,
    NMEA_BAD_CHECKSUM,
    NMEA_BAD_FORMAT
} nmea_result_t;

typedef struct {
    char     line[NMEA_LINE_MAX];
    uint8_t  len;
    bool     active;
    bool     overflowed;
    uint32_t sentences;
    uint32_t rmc_ok;
    uint32_t bad_checksum;
    uint32_t bad_format;
    uint32_t overflow;
} nmea_parser_t;

void nmea_init(nmea_parser_t *p);

/**
 * Push one received byte.
 * @param out filled when the return value is NMEA_EV_RMC
 */
nmea_event_t nmea_feed(nmea_parser_t *p, uint8_t byte, gps_fix_t *out, uint32_t now_ms);

/**
 * Parse a complete NUL terminated sentence (with or without CR/LF).
 * Used by the host unit tests and by the byte feeder.
 */
nmea_result_t nmea_parse_line(const char *line, gps_fix_t *out);

/** XOR checksum of the bytes between '$' and '*'. */
uint8_t nmea_checksum(const char *body, uint8_t len);

/** Human readable driver version, e.g. "nmea 1.0". */
const char *nmea_version(void);

#ifdef __cplusplus
}
#endif

#endif /* NMEA_H */
