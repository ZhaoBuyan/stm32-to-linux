#include "w25qxx.h"

#include <string.h>

#define CMD_WRITE_ENABLE 0x06U
#define CMD_READ_STATUS1 0x05U
#define CMD_READ_DATA 0x03U
#define CMD_PAGE_PROGRAM 0x02U
#define CMD_SECTOR_ERASE 0x20U
#define CMD_BLOCK_ERASE 0xD8U
#define CMD_JEDEC_ID 0x9FU
#define CMD_RELEASE_POWER_DOWN 0xABU

#define STATUS_BUSY 0x01U

static bool cs_low(w25qxx_t *dev)
{
    dev->plat->gpio_write(PIN_FLASH_CS, false);
    return true;
}

static void cs_high(w25qxx_t *dev)
{
    dev->plat->gpio_write(PIN_FLASH_CS, true);
}

static bool xfer(w25qxx_t *dev, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    if ((dev == NULL) || (dev->plat == NULL) || (dev->plat->spi_transfer == NULL)) {
        return false;
    }
    if (!dev->plat->spi_transfer(tx, rx, len)) {
        dev->error_count++;
        return false;
    }
    return true;
}

static bool read_status(w25qxx_t *dev, uint8_t *status)
{
    uint8_t cmd = CMD_READ_STATUS1;
    uint8_t val = 0xFFU;
    bool ok;

    cs_low(dev);
    ok = xfer(dev, &cmd, NULL, 1U);
    if (ok) {
        ok = xfer(dev, NULL, &val, 1U);
    }
    cs_high(dev);
    if (ok) {
        *status = val;
    }
    return ok;
}

static bool write_enable(w25qxx_t *dev)
{
    uint8_t cmd = CMD_WRITE_ENABLE;

    cs_low(dev);
    {
        bool ok = xfer(dev, &cmd, NULL, 1U);
        cs_high(dev);
        return ok;
    }
}

static bool wait_ready(w25qxx_t *dev, uint32_t timeout_ms)
{
    uint32_t start = dev->plat->now_ms();
    uint8_t status = 0U;

    for (;;) {
        if (!read_status(dev, &status)) {
            return false;
        }
        if ((status & STATUS_BUSY) == 0U) {
            return true;
        }
        if ((uint32_t)(dev->plat->now_ms() - start) > timeout_ms) {
            dev->error_count++;
            return false;
        }
    }
}

bool w25qxx_read_jedec_id(w25qxx_t *dev, uint32_t *id)
{
    uint8_t cmd = CMD_JEDEC_ID;
    uint8_t rx[3] = {0U, 0U, 0U};
    bool ok;

    if ((dev == NULL) || (id == NULL)) {
        return false;
    }
    cs_low(dev);
    ok = xfer(dev, &cmd, NULL, 1U);
    if (ok) {
        ok = xfer(dev, NULL, rx, 3U);
    }
    cs_high(dev);
    if (!ok) {
        return false;
    }
    dev->jedec_id = ((uint32_t)rx[0] << 16) | ((uint32_t)rx[1] << 8) | (uint32_t)rx[2];
    *id = dev->jedec_id;
    return true;
}

bool w25qxx_init(w25qxx_t *dev, const platform_t *plat)
{
    uint32_t id = 0U;
    uint8_t cmd = CMD_RELEASE_POWER_DOWN;

    if (dev == NULL) {
        return false;
    }
    dev->plat = plat;
    if (dev->plat == NULL) {
        return false;
    }
    dev->ready = false;
    dev->error_count = 0U;
    cs_high(dev);
    dev->plat->delay_ms(1U);

    /* Wake up from deep power down, then identify the chip. */
    cs_low(dev);
    (void)xfer(dev, &cmd, NULL, 1U);
    cs_high(dev);
    dev->plat->delay_ms(1U);

    if (!w25qxx_read_jedec_id(dev, &id)) {
        return false;
    }
    dev->ready = (id == W25Q_MAGIC_ID);
    return dev->ready;
}

static bool check_range(w25qxx_t *dev, uint32_t addr, uint32_t len)
{
    if ((dev == NULL) || !dev->ready) {
        return false;
    }
    if ((addr >= W25Q_LOW16M) || (len > (W25Q_LOW16M - addr))) {
        dev->error_count++;
        return false;
    }
    return true;
}

bool w25qxx_read(w25qxx_t *dev, uint32_t addr, void *buf, uint32_t len)
{
    uint8_t cmd[4];
    bool ok;

    if (!check_range(dev, addr, len) || (buf == NULL)) {
        return false;
    }
    cmd[0] = CMD_READ_DATA;
    cmd[1] = (uint8_t)(addr >> 16);
    cmd[2] = (uint8_t)(addr >> 8);
    cmd[3] = (uint8_t)addr;
    cs_low(dev);
    ok = xfer(dev, cmd, NULL, 4U);
    if (ok && (len > 0U)) {
        ok = xfer(dev, NULL, (uint8_t *)buf, (uint16_t)len);
    }
    cs_high(dev);
    return ok;
}

bool w25qxx_page_program(w25qxx_t *dev, uint32_t addr, const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;

    if (!check_range(dev, addr, len) || ((buf == NULL) && (len > 0U))) {
        return false;
    }
    while (len > 0U) {
        uint32_t page_left = FLASH_PAGE_SIZE - (addr & (FLASH_PAGE_SIZE - 1U));
        uint32_t chunk = (len < page_left) ? len : page_left;
        uint8_t cmd[4];
        bool ok;

        if (!write_enable(dev)) {
            return false;
        }
        cmd[0] = CMD_PAGE_PROGRAM;
        cmd[1] = (uint8_t)(addr >> 16);
        cmd[2] = (uint8_t)(addr >> 8);
        cmd[3] = (uint8_t)addr;
        cs_low(dev);
        ok = xfer(dev, cmd, NULL, 4U);
        if (ok && (chunk > 0U)) {
            ok = xfer(dev, p, NULL, (uint16_t)chunk);
        }
        cs_high(dev);
        if (!ok || !wait_ready(dev, 20U)) {
            return false;
        }
        addr += chunk;
        p += chunk;
        len -= chunk;
    }
    return true;
}

static bool erase_cmd(w25qxx_t *dev, uint32_t addr, uint8_t cmd_byte, uint32_t timeout_ms)
{
    uint8_t cmd[4];
    bool ok;

    if (!check_range(dev, addr, 1U)) {
        return false;
    }
    if (!write_enable(dev)) {
        return false;
    }
    cmd[0] = cmd_byte;
    cmd[1] = (uint8_t)(addr >> 16);
    cmd[2] = (uint8_t)(addr >> 8);
    cmd[3] = (uint8_t)addr;
    cs_low(dev);
    ok = xfer(dev, cmd, NULL, 4U);
    cs_high(dev);
    if (!ok) {
        return false;
    }
    return wait_ready(dev, timeout_ms);
}

bool w25qxx_erase_sector(w25qxx_t *dev, uint32_t addr)
{
    return erase_cmd(dev, addr & ~(FLASH_SECTOR_SIZE - 1U), CMD_SECTOR_ERASE, 1000U);
}

bool w25qxx_erase_block64k(w25qxx_t *dev, uint32_t addr)
{
    return erase_cmd(dev, addr & ~0xFFFFU, CMD_BLOCK_ERASE, 4000U);
}

/* ------------------------------------------------------------------------- */
/* flash_if adapter                                                           */
/* ------------------------------------------------------------------------- */

static bool if_read(void *ctx, uint32_t addr, void *buf, uint32_t len)
{
    return w25qxx_read((w25qxx_t *)ctx, addr, buf, len);
}

static bool if_program(void *ctx, uint32_t addr, const void *buf, uint32_t len)
{
    return w25qxx_page_program((w25qxx_t *)ctx, addr, buf, len);
}

static bool if_erase_sector(void *ctx, uint32_t addr)
{
    return w25qxx_erase_sector((w25qxx_t *)ctx, addr);
}

static bool if_erase_block(void *ctx, uint32_t addr)
{
    return w25qxx_erase_block64k((w25qxx_t *)ctx, addr);
}

void w25qxx_bind(w25qxx_t *dev, flash_if_t *out)
{
    out->ctx = dev;
    out->capacity = W25Q_LOW16M;
    out->read = if_read;
    out->program = if_program;
    out->erase_sector = if_erase_sector;
    out->erase_block = if_erase_block;
}
