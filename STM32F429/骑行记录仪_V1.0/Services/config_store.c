#include "config_store.h"

#include <string.h>

#include "bytes.h"
#include "util_crc.h"

#define CONFIG_MAGIC0 'B'
#define CONFIG_MAGIC1 'K'
#define CONFIG_MAGIC2 'C'
#define CONFIG_MAGIC3 'F'
#define CONFIG_VERSION 1U

static uint32_t slot_addr(uint8_t slot)
{
    return (slot == 0U) ? CONFIG_SLOT_A : CONFIG_SLOT_B;
}

static void record_encode(uint8_t *buf, uint32_t seq, const app_config_t *cfg)
{
    memset(buf, 0, CONFIG_RECORD_SIZE);
    buf[0] = CONFIG_MAGIC0;
    buf[1] = CONFIG_MAGIC1;
    buf[2] = CONFIG_MAGIC2;
    buf[3] = CONFIG_MAGIC3;
    wr_u16(&buf[4], CONFIG_VERSION);
    wr_u16(&buf[6], CONFIG_RECORD_SIZE);
    wr_u32(&buf[8], seq);
    buf[12] = cfg->brightness;
    buf[13] = cfg->gps_timeout_s;
    buf[14] = cfg->log_interval_s;
    buf[15] = cfg->speed_unit;
    buf[16] = cfg->crash_sensitivity;
    buf[17] = cfg->flags;
    wr_u16(&buf[28], crc16_ccitt_false(buf, 28U));
}

static bool record_decode(const uint8_t *buf, app_config_t *cfg, uint32_t *seq)
{
    if ((buf[0] != CONFIG_MAGIC0) || (buf[1] != CONFIG_MAGIC1) ||
        (buf[2] != CONFIG_MAGIC2) || (buf[3] != CONFIG_MAGIC3)) {
        return false;
    }
    if ((rd_u16(&buf[4]) != CONFIG_VERSION) || (rd_u16(&buf[6]) != CONFIG_RECORD_SIZE)) {
        return false;
    }
    if (rd_u16(&buf[28]) != crc16_ccitt_false(buf, 28U)) {
        return false;
    }
    cfg->brightness = buf[12];
    cfg->gps_timeout_s = buf[13];
    cfg->log_interval_s = buf[14];
    cfg->speed_unit = buf[15];
    cfg->crash_sensitivity = buf[16];
    cfg->flags = buf[17];
    cfg->reserved = 0U;
    app_config_sanitize(cfg);
    *seq = rd_u32(&buf[8]);
    return true;
}

void config_store_init(config_store_t *cs)
{
    memset(cs, 0, sizeof(*cs));
    app_config_defaults(&cs->cfg);
    cs->seq = 0U;
    cs->slot = 0U;
    cs->valid = false;
}

bool config_store_load(flash_if_t *flash, config_store_t *cs)
{
    uint8_t buf[CONFIG_RECORD_SIZE];
    uint8_t slot;
    uint32_t best_seq = 0U;
    bool found = false;
    app_config_t cfg;

    app_config_defaults(&cs->cfg);
    cs->seq = 0U;
    cs->valid = false;
    cs->slot = 1U; /* force the first save into slot A */

    for (slot = 0U; slot < 2U; slot++) {
        uint32_t seq;

        if (!flash_read(flash, slot_addr(slot), buf, CONFIG_RECORD_SIZE)) {
            continue;
        }
        if (!record_decode(buf, &cfg, &seq)) {
            continue;
        }
        if (!found || (seq > best_seq)) {
            best_seq = seq;
            cs->cfg = cfg;
            cs->seq = seq;
            cs->slot = slot;
            cs->valid = true;
            found = true;
        }
    }
    return found;
}

bool config_store_save(flash_if_t *flash, config_store_t *cs, const app_config_t *cfg)
{
    uint8_t buf[CONFIG_RECORD_SIZE];
    uint8_t target = (uint8_t)(cs->slot == 0U ? 1U : 0U);
    uint32_t seq = cs->seq + 1U;
    app_config_t copy = *cfg;

    app_config_sanitize(&copy);
    record_encode(buf, seq, &copy);

    if (!flash_erase_sector(flash, slot_addr(target))) {
        return false;
    }
    if (!flash_program(flash, slot_addr(target), buf, CONFIG_RECORD_SIZE)) {
        return false;
    }
    {
        uint8_t verify[CONFIG_RECORD_SIZE];
        app_config_t check;
        uint32_t check_seq;

        if (!flash_read(flash, slot_addr(target), verify, CONFIG_RECORD_SIZE)) {
            return false;
        }
        if (!record_decode(verify, &check, &check_seq) || (check_seq != seq)) {
            return false;
        }
        if ((check.brightness != copy.brightness) ||
            (check.gps_timeout_s != copy.gps_timeout_s) ||
            (check.log_interval_s != copy.log_interval_s) ||
            (check.speed_unit != copy.speed_unit) ||
            (check.crash_sensitivity != copy.crash_sensitivity) ||
            (check.flags != copy.flags)) {
            return false;
        }
    }
    cs->cfg = copy;
    cs->seq = seq;
    cs->slot = target;
    cs->valid = true;
    return true;
}
