#include "board.h"
#include <string.h>

/* W25Q256JV Rev. I, standard SPI 4-byte opcodes. No chip erase, status
 * register writes, address-mode switches, or implicit formatting. */
static void select_flash(bool active) {
    HAL_GPIO_WritePin(NOR_CS_GPIO_Port,NOR_CS_Pin,active?GPIO_PIN_RESET:GPIO_PIN_SET);
}
static bool send_bytes(const void *p,unsigned n) {
    return HAL_SPI_Transmit(&hspi5,(uint8_t *)p,(uint16_t)n,20)==HAL_OK;
}
static bool read_bytes(void *p,unsigned n) {
    memset(p,0xff,n);
    return HAL_SPI_Receive(&hspi5,(uint8_t *)p,(uint16_t)n,20)==HAL_OK;
}
static bool query(uint8_t cmd,uint8_t *answer,unsigned n) {
    select_flash(true);
    bool ok=send_bytes(&cmd,1) && (n==0 || read_bytes(answer,n));
    select_flash(false);
    return ok;
}
static bool wait_ready(uint32_t timeout_ms) {
    uint32_t start=HAL_GetTick();
    do {
        uint8_t sr;
        if (!query(0x05,&sr,1)) return false;
        if (!(sr&1)) return true;
        vTaskDelay(pdMS_TO_TICKS(1));
    } while (HAL_GetTick()-start<=timeout_ms);
    return false;
}
static bool write_enable(void) {
    uint8_t sr;
    return wait_ready(520) && query(0x06,NULL,0) && query(0x05,&sr,1) && (sr&2u);
}
static bool command(uint8_t op,uint32_t addr) {
    uint8_t v[]={op,(uint8_t)(addr>>24),(uint8_t)(addr>>16),(uint8_t)(addr>>8),(uint8_t)addr};
    return send_bytes(v,sizeof(v));
}
static bool flash_read(void *ctx,uint32_t addr,void *dst,size_t n) {
    (void)ctx;
    if (!n || n>JR_PAGE || addr<JR_CFG_BASE || addr>JR_FLASH_END-n) return false;
    select_flash(true);
    bool ok=command(0x13,addr)&&read_bytes(dst,(unsigned)n);
    select_flash(false);
    /* A full slot scan can take seconds. Let the display and UART tasks run
     * between groups of 16 pages once CS is high, keeping the data lock. */
    if ((addr & (JR_SECTOR-1u)) == JR_SECTOR-JR_PAGE) vTaskDelay(1);
    return ok;
}
static bool flash_write(void *ctx,uint32_t addr,const void *page) {
    (void)ctx;
    if ((addr%JR_PAGE)||addr<JR_CFG_BASE||addr>JR_FLASH_END-JR_PAGE||!write_enable()) return false;
    select_flash(true);
    bool ok=command(0x12,addr)&&send_bytes(page,JR_PAGE);
    select_flash(false);
    return ok && wait_ready(20);
}
static bool erase_sector(void *ctx,uint32_t addr) {
    (void)ctx;
    if ((addr%JR_SECTOR)||addr<JR_CFG_BASE||addr>JR_FLASH_END-JR_SECTOR||!write_enable()) return false;
    select_flash(true);
    bool ok=command(0x21,addr);
    select_flash(false);
    return ok && wait_ready(600);
}
bool nor_open(JrIo *io,uint32_t *jedec) {
    *jedec=0;
    select_flash(false);
    if (!wait_ready(600)) return false;
    uint8_t id[3];
    if (!query(0x9f,id,3)) return false;
    *jedec=((uint32_t)id[0]<<16)|((uint32_t)id[1]<<8)|id[2];
    if (*jedec!=0xef4019u) return false;
    uint8_t sr1=0,sr2=0;
    if (!query(0x05,&sr1,1)||!query(0x35,&sr2,1)||(sr1&0x1cu)||(sr2&0x40u)) return false;
    io->ctx=NULL;
    io->read=flash_read;
    io->program=flash_write;
    io->erase=erase_sector;
    return true;
}
