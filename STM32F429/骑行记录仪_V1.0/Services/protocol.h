/**
 * @file    protocol.h
 * @brief   PC <-> device binary protocol (task book section 7).
 *
 * Frame layout (little endian):
 *   SOF(2)=A5 5A | Ver(1)=01 | Cmd(1) | Seq(1) | Len(2) | Payload(0..64) | CRC16(2)
 * CRC-16/CCITT-FALSE over Ver..Payload, transmitted low byte first.
 *
 * The parser is a byte stream state machine: it recovers from noise, split
 * frames, merged frames, bad CRC, invalid length and inter-byte timeouts.
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PROTO_SOF0 0xA5U
#define PROTO_SOF1 0x5AU
#define PROTO_VERSION 0x01U
#define PROTO_MAX_PAYLOAD 64U
#define PROTO_INTERBYTE_TIMEOUT_MS 300U

/* Command ids (request); responses use cmd | 0x80. */
#define CMD_GET_INFO 0x01U
#define CMD_GET_STATUS 0x02U
#define CMD_GET_CONFIG 0x03U
#define CMD_SET_CONFIG 0x04U
#define CMD_START_TRIP 0x10U
#define CMD_PAUSE_TRIP 0x11U
#define CMD_RESUME_TRIP 0x12U
#define CMD_STOP_TRIP 0x13U
#define CMD_LIST_TRIPS 0x20U
#define CMD_READ_TRIP_CHUNK 0x21U
#define CMD_GET_TRIP_SUMMARY 0x22U
#define CMD_EVENT_REPORT 0x82U /* device -> PC, unsolicited */

/* Response result codes. */
#define RES_OK 0x00U
#define RES_BAD_STATE 0x01U
#define RES_BAD_PARAM 0x02U
#define RES_NO_DATA 0x03U
#define RES_BUSY 0x04U
#define RES_INTERNAL 0x05U

typedef struct {
    uint8_t  cmd;
    uint8_t  seq;
    uint16_t len;
    uint8_t  payload[PROTO_MAX_PAYLOAD];
    uint32_t tick_ms;
} proto_frame_t;

typedef void (*proto_frame_cb)(const proto_frame_t *frame, void *ctx);

typedef struct {
    uint8_t  state;
    uint8_t  cmd;
    uint8_t  seq;
    uint8_t  version;
    uint16_t len;
    uint16_t index;
    uint16_t crc_calc;
    uint8_t  crc_lo;
    uint8_t  payload[PROTO_MAX_PAYLOAD];
    uint32_t last_byte_ms;
    uint32_t frames_ok;
    uint32_t err_crc;
    uint32_t err_len;
    uint32_t err_version;
    uint32_t err_timeout;
    uint32_t bytes_rx;
    proto_frame_cb cb;
    void *cb_ctx;
} proto_parser_t;

void proto_init(proto_parser_t *p, proto_frame_cb cb, void *ctx);

/** Drop a partial frame (also used on UART error). */
void proto_reset(proto_parser_t *p);

/** Feed received bytes. Safe to call with len == 0. */
void proto_feed(proto_parser_t *p, const uint8_t *data, uint16_t len, uint32_t now_ms);

/** Must be called periodically to detect a stalled half frame. */
void proto_poll(proto_parser_t *p, uint32_t now_ms);

/**
 * Encode one frame.
 * @return total frame length, or 0 when payload/len is invalid or cap is small.
 */
uint16_t proto_encode(uint8_t cmd, uint8_t seq, const uint8_t *payload, uint16_t len,
                      uint8_t *out, uint16_t cap);

/** Encode a response frame (cmd | 0x80) with payload[0] = result code. */
uint16_t proto_encode_result(uint8_t cmd, uint8_t seq, uint8_t result,
                             const uint8_t *data, uint16_t data_len,
                             uint8_t *out, uint16_t cap);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_H */
