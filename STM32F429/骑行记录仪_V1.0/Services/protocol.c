#include "protocol.h"

#include <string.h>

#include "util_crc.h"

enum {
    ST_SOF0 = 0,
    ST_SOF1,
    ST_VERSION,
    ST_CMD,
    ST_SEQ,
    ST_LEN_LO,
    ST_LEN_HI,
    ST_PAYLOAD,
    ST_CRC_LO,
    ST_CRC_HI
};

static void parser_reset_state(proto_parser_t *p)
{
    p->state = ST_SOF0;
    p->index = 0U;
    p->len = 0U;
    p->crc_calc = 0xFFFFU;
}

void proto_init(proto_parser_t *p, proto_frame_cb cb, void *ctx)
{
    memset(p, 0, sizeof(*p));
    p->cb = cb;
    p->cb_ctx = ctx;
    parser_reset_state(p);
}

void proto_reset(proto_parser_t *p)
{
    parser_reset_state(p);
}

static void send_frame(proto_parser_t *p, uint32_t now_ms)
{
    proto_frame_t f;

    f.cmd = p->cmd;
    f.seq = p->seq;
    f.len = p->len;
    memcpy(f.payload, p->payload, p->len);
    f.tick_ms = now_ms;
    p->frames_ok++;
    if (p->cb != NULL) {
        p->cb(&f, p->cb_ctx);
    }
}

void proto_feed(proto_parser_t *p, const uint8_t *data, uint16_t len, uint32_t now_ms)
{
    uint16_t i;

    if ((data == NULL) || (len == 0U)) {
        return;
    }
    p->last_byte_ms = now_ms;
    p->bytes_rx += len;

    for (i = 0U; i < len; i++) {
        uint8_t b = data[i];

        switch (p->state) {
        case ST_SOF0:
            if (b == PROTO_SOF0) {
                p->state = ST_SOF1;
            }
            break;

        case ST_SOF1:
            if (b == PROTO_SOF1) {
                p->state = ST_VERSION;
                p->crc_calc = 0xFFFFU;
            } else if (b != PROTO_SOF0) {
                p->state = ST_SOF0;
            }
            /* b == SOF0 stays here: handles A5 A5 5A */
            break;

        case ST_VERSION:
            if (b != PROTO_VERSION) {
                p->err_version++;
                parser_reset_state(p);
                break;
            }
            p->version = b;
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            p->state = ST_CMD;
            break;

        case ST_CMD:
            p->cmd = b;
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            p->state = ST_SEQ;
            break;

        case ST_SEQ:
            p->seq = b;
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            p->state = ST_LEN_LO;
            break;

        case ST_LEN_LO:
            p->len = b;
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            p->state = ST_LEN_HI;
            break;

        case ST_LEN_HI:
            p->len = (uint16_t)(p->len | ((uint16_t)b << 8));
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            if (p->len > PROTO_MAX_PAYLOAD) {
                p->err_len++;
                parser_reset_state(p); /* resync on the next SOF */
                break;
            }
            p->index = 0U;
            p->state = (p->len == 0U) ? ST_CRC_LO : ST_PAYLOAD;
            break;

        case ST_PAYLOAD:
            p->payload[p->index++] = b;
            p->crc_calc = crc16_ccitt_false_update(p->crc_calc, &b, 1U);
            if (p->index >= p->len) {
                p->state = ST_CRC_LO;
            }
            break;

        case ST_CRC_LO:
            p->crc_lo = b;
            p->state = ST_CRC_HI;
            break;

        case ST_CRC_HI: {
            uint16_t crc_rx = (uint16_t)(p->crc_lo | ((uint16_t)b << 8));

            if (crc_rx == p->crc_calc) {
                send_frame(p, now_ms);
            } else {
                p->err_crc++;
            }
            parser_reset_state(p);
            break;
        }

        default:
            parser_reset_state(p);
            break;
        }
    }
}

void proto_poll(proto_parser_t *p, uint32_t now_ms)
{
    if ((p->state != ST_SOF0) &&
        ((uint32_t)(now_ms - p->last_byte_ms) > PROTO_INTERBYTE_TIMEOUT_MS)) {
        p->err_timeout++;
        parser_reset_state(p);
    }
}

uint16_t proto_encode(uint8_t cmd, uint8_t seq, const uint8_t *payload, uint16_t len,
                      uint8_t *out, uint16_t cap)
{
    uint16_t total = (uint16_t)(9U + len);
    uint16_t crc;
    uint16_t i;

    if ((out == NULL) || (len > PROTO_MAX_PAYLOAD) || (total > cap)) {
        return 0U;
    }
    out[0] = PROTO_SOF0;
    out[1] = PROTO_SOF1;
    out[2] = PROTO_VERSION;
    out[3] = cmd;
    out[4] = seq;
    out[5] = (uint8_t)(len & 0xFFU);
    out[6] = (uint8_t)(len >> 8);
    for (i = 0U; i < len; i++) {
        out[7U + i] = (payload != NULL) ? payload[i] : 0U;
    }
    crc = crc16_ccitt_false(&out[2], (size_t)(5U + len));
    out[7U + len] = (uint8_t)(crc & 0xFFU);
    out[8U + len] = (uint8_t)(crc >> 8);
    return total;
}

uint16_t proto_encode_result(uint8_t cmd, uint8_t seq, uint8_t result,
                             const uint8_t *data, uint16_t data_len,
                             uint8_t *out, uint16_t cap)
{
    uint8_t payload[PROTO_MAX_PAYLOAD];

    if (data_len > (PROTO_MAX_PAYLOAD - 1U)) {
        return 0U;
    }
    payload[0] = result;
    if ((data != NULL) && (data_len > 0U)) {
        memcpy(&payload[1], data, data_len);
    }
    return proto_encode((uint8_t)(cmd | 0x80U), seq, payload, (uint16_t)(data_len + 1U), out, cap);
}
