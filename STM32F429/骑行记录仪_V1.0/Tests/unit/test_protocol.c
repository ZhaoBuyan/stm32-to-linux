#include "test_util.h"

#include "protocol.h"

typedef struct {
    proto_frame_t frames[8];
    int count;
} capture_t;

static void on_frame(const proto_frame_t *f, void *ctx)
{
    capture_t *c = (capture_t *)ctx;

    if (c->count < 8) {
        c->frames[c->count] = *f;
    }
    c->count++;
}

void test_protocol(void)
{
    uint8_t buf[128];
    uint16_t n;
    proto_parser_t p;
    capture_t cap;

    memset(&cap, 0, sizeof(cap));
    proto_init(&p, on_frame, &cap);

    /* ---- encoding layout ---- */
    {
        uint8_t payload[3] = {0x11U, 0x22U, 0x33U};

        n = proto_encode(CMD_GET_INFO, 7U, payload, 3U, buf, sizeof(buf));
        CHECK_EQ_I(n, 12);
        CHECK_EQ_I(buf[0], 0xA5);
        CHECK_EQ_I(buf[1], 0x5A);
        CHECK_EQ_I(buf[2], PROTO_VERSION);
        CHECK_EQ_I(buf[3], CMD_GET_INFO);
        CHECK_EQ_I(buf[4], 7);
        CHECK_EQ_I(buf[5], 3);
        CHECK_EQ_I(buf[6], 0);
        CHECK_EQ_I(buf[7], 0x11);

        /* CRC must be over version..payload */
        {
            uint8_t expected[128];
            uint16_t inner = proto_encode(CMD_GET_INFO, 7U, payload, 3U, expected, sizeof(expected));
            uint16_t crc = (uint16_t)(buf[n - 2U] | ((uint16_t)buf[n - 1U] << 8));

            CHECK_EQ_I(inner, n);
            CHECK_EQ_I(crc, (uint16_t)(expected[n - 2U] | ((uint16_t)expected[n - 1U] << 8)));
        }
    }

    /* ---- one complete frame ---- */
    memset(&cap, 0, sizeof(cap));
    proto_feed(&p, buf, n, 100U);
    CHECK_EQ_I(cap.count, 1);
    CHECK_EQ_I(cap.frames[0].cmd, CMD_GET_INFO);
    CHECK_EQ_I(cap.frames[0].seq, 7);
    CHECK_EQ_I(cap.frames[0].len, 3);
    CHECK_EQ_I(cap.frames[0].payload[2], 0x33);
    CHECK_EQ_I(p.frames_ok, 1);

    /* ---- byte-by-byte, with a pause below the timeout ---- */
    memset(&cap, 0, sizeof(cap));
    proto_reset(&p);
    {
        uint16_t i;

        for (i = 0U; i < n; i++) {
            proto_feed(&p, &buf[i], 1U, 200U + i);
            proto_poll(&p, 200U + i);
        }
    }
    CHECK_EQ_I(cap.count, 1);

    /* ---- two frames in one buffer ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t two[256];
        uint16_t a = proto_encode(CMD_START_TRIP, 1U, NULL, 0U, two, sizeof(two));
        uint16_t b = proto_encode(CMD_STOP_TRIP, 2U, NULL, 0U, two + a, sizeof(two) - a);

        proto_feed(&p, two, (uint16_t)(a + b), 1000U);
        CHECK_EQ_I(cap.count, 2);
        CHECK_EQ_I(cap.frames[0].cmd, CMD_START_TRIP);
        CHECK_EQ_I(cap.frames[1].cmd, CMD_STOP_TRIP);
    }

    /* ---- bad CRC is dropped, the next frame still parses ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t two[256];
        uint16_t a = proto_encode(CMD_GET_STATUS, 3U, NULL, 0U, two, sizeof(two));
        uint16_t b;

        two[a - 1U] ^= 0xFFU; /* corrupt CRC */
        b = proto_encode(CMD_GET_STATUS, 4U, NULL, 0U, two + a, sizeof(two) - a);
        proto_feed(&p, two, (uint16_t)(a + b), 2000U);
        CHECK_EQ_I(cap.count, 1);
        CHECK_EQ_I(cap.frames[0].seq, 4);
        CHECK_EQ_I(p.err_crc, 1);
    }

    /* ---- Len > 64 is rejected, parser recovers ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t bad[8] = {0xA5U, 0x5AU, 0x01U, 0x10U, 0x01U, 65U, 0x00U, 0x00U};
        uint8_t good[32];
        uint16_t gn = proto_encode(CMD_GET_INFO, 9U, NULL, 0U, good, sizeof(good));

        proto_feed(&p, bad, sizeof(bad), 3000U);
        CHECK_EQ_I(p.err_len, 1);
        proto_feed(&p, good, gn, 3000U);
        CHECK_EQ_I(cap.count, 1);
        CHECK_EQ_I(cap.frames[0].seq, 9);
    }

    /* ---- noise, then a valid frame ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t good[32];
        uint16_t gn = proto_encode(CMD_GET_CONFIG, 10U, NULL, 0U, good, sizeof(good));
        uint8_t noise[6] = {0x00U, 0xFFU, 0xA5U, 0x00U, 0x5AU, 0x42U};

        proto_feed(&p, noise, sizeof(noise), 4000U);
        proto_feed(&p, good, gn, 4000U);
        CHECK_EQ_I(cap.count, 1);
        CHECK_EQ_I(cap.frames[0].seq, 10);
    }

    /* ---- A5 A5 5A is a valid SOF ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t good[32];
        uint16_t gn = proto_encode(CMD_GET_INFO, 11U, NULL, 0U, good, sizeof(good));
        uint8_t dup_sof[64];
        uint16_t total = 0U;

        dup_sof[total++] = 0xA5U;
        memcpy(&dup_sof[total], good, gn);
        total = (uint16_t)(total + gn);
        proto_feed(&p, dup_sof, total, 5000U);
        CHECK_EQ_I(cap.count, 1);
        CHECK_EQ_I(cap.frames[0].seq, 11);
    }

    /* ---- wrong version ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t bad[16] = {0xA5U, 0x5AU, 0x02U, 0x01U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U};

        proto_feed(&p, bad, sizeof(bad), 6000U);
        CHECK_EQ_I(cap.count, 0);
        CHECK_EQ_I(p.err_version, 1);
    }

    /* ---- half frame times out and resynchronises ---- */
    proto_reset(&p);
    memset(&cap, 0, sizeof(cap));
    {
        uint8_t good[32];
        uint16_t gn = proto_encode(CMD_LIST_TRIPS, 12U, NULL, 0U, good, sizeof(good));

        proto_feed(&p, good, 5U, 7000U);
        proto_poll(&p, 7100U);
        CHECK_EQ_I(p.err_timeout, 0);
        proto_poll(&p, 7400U);
        CHECK_EQ_I(p.err_timeout, 1);
        CHECK_EQ_I((int)p.state, 0);
        proto_feed(&p, good, gn, 8000U);
        CHECK_EQ_I(cap.count, 1);
        CHECK_EQ_I(cap.frames[0].seq, 12);
    }

    /* ---- encode limits ---- */
    {
        uint8_t payload[PROTO_MAX_PAYLOAD + 1U] = {0};

        CHECK_EQ_I(proto_encode(CMD_GET_INFO, 1U, payload, PROTO_MAX_PAYLOAD + 1U, buf, sizeof(buf)), 0);
        CHECK_EQ_I(proto_encode(CMD_GET_INFO, 1U, payload, PROTO_MAX_PAYLOAD, buf, 10U), 0);
        CHECK_EQ_I(proto_encode(CMD_GET_INFO, 1U, payload, PROTO_MAX_PAYLOAD, buf, sizeof(buf)),
                   (int)(9U + PROTO_MAX_PAYLOAD));
    }

    /* ---- response encoding sets the response bit ---- */
    {
        uint8_t data[2] = {0xAAU, 0xBBU};

        n = proto_encode_result(CMD_GET_INFO, 3U, RES_OK, data, 2U, buf, sizeof(buf));
        proto_reset(&p);
        memset(&cap, 0, sizeof(cap));
        proto_feed(&p, buf, n, 9000U);
        CHECK_EQ_I(cap.frames[0].cmd, (uint8_t)(CMD_GET_INFO | 0x80U));
        CHECK_EQ_I(cap.frames[0].payload[0], RES_OK);
        CHECK_EQ_I(cap.frames[0].payload[2], 0xBB);
    }
}
