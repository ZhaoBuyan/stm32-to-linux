#include "board.h"
#include <string.h>

/* ISO/IEC 14443-A single-tag identification only. Re-select after a WUPA so
 * the debounce layer can tell a card still in the field from a new tap. */
enum {
    COMMAND=0x01, COM_IRQ=0x04, ERROR_REG=0x06, FIFO_DATA=0x09, FIFO_LEN=0x0a,
    CONTROL=0x0c, FRAMING=0x0d, MODE_REG=0x11, TX_MODE=0x12, RX_MODE=0x13,
    TX_CONTROL=0x14, TX_ASK=0x15, MOD_WIDTH=0x24, T_MODE=0x2a, T_PRE=0x2b,
    T_RELOAD_H=0x2c, T_RELOAD_L=0x2d, VERSION_REG=0x37
};
static bool bus_fault;
static uint8_t reg_io(uint8_t adr,uint8_t value,bool read) {
    uint8_t in[2]={0};
    uint8_t out[2]={(uint8_t)((adr<<1)|(read?0x80u:0u)),value};
    HAL_GPIO_WritePin(RF_CS_GPIO_Port,RF_CS_Pin,GPIO_PIN_RESET);
    if (HAL_SPI_TransmitReceive(&hspi1,out,in,2,3)!=HAL_OK) bus_fault=true;
    HAL_GPIO_WritePin(RF_CS_GPIO_Port,RF_CS_Pin,GPIO_PIN_SET);
    return in[1];
}
static uint8_t rd(uint8_t r) {return reg_io(r,0,true);}
static void wr(uint8_t r,uint8_t d) {(void)reg_io(r,d,false);}

bool reader_init(void) {
    bus_fault=false;
    HAL_GPIO_WritePin(RF_RST_GPIO_Port,RF_RST_Pin,GPIO_PIN_RESET);
    vTaskDelay(pdMS_TO_TICKS(3));
    HAL_GPIO_WritePin(RF_RST_GPIO_Port,RF_RST_Pin,GPIO_PIN_SET);
    vTaskDelay(pdMS_TO_TICKS(55));
    uint8_t v=rd(VERSION_REG);
    if (v!=0x91 && v!=0x92 && v!=0x90 && v!=0x88) return false;
    wr(TX_MODE,0);wr(RX_MODE,0);wr(MOD_WIDTH,0x26);
    wr(T_MODE,0x80);wr(T_PRE,0xa9); /* 13.56 MHz / 339 = 40 kHz */
    wr(T_RELOAD_H,0);wr(T_RELOAD_L,180); /* 4.5 ms */
    wr(TX_ASK,0x40);wr(MODE_REG,0x3d);
    wr(TX_CONTROL,(uint8_t)(rd(TX_CONTROL)|3u));
    vTaskDelay(pdMS_TO_TICKS(6));
    return !bus_fault;
}

static void append_crc(uint8_t *a,unsigned n) {
    uint16_t crc=0x6363;
    for (unsigned k=0;k<n;++k) {
        uint8_t v=(uint8_t)(a[k]^crc);
        v^=(uint8_t)(v<<4);
        crc=(uint16_t)((crc>>8)^((uint16_t)v<<8)^((uint16_t)v<<3)^(v>>4));
    }
    a[n]=(uint8_t)crc;a[n+1]=(uint8_t)(crc>>8);
}

/* >0 byte count, 0 empty RF field, -1 communication fault or collision. */
static int transceive(const uint8_t *tx,unsigned n,unsigned last,uint8_t *rx,unsigned cap) {
    wr(COMMAND,0);wr(COM_IRQ,0x7f);wr(FIFO_LEN,0x80);
    for (unsigned i=0;i<n;++i) wr(FIFO_DATA,tx[i]);
    wr(FRAMING,(uint8_t)last);
    wr(COMMAND,0x0c);
    wr(FRAMING,(uint8_t)(last|0x80));
    uint32_t start=board_us();
    uint8_t irq;
    do {
        irq=rd(COM_IRQ);
        if (bus_fault||board_us()-start>16000u) return -1;
        if (!(irq&0x33)) vTaskDelay(pdMS_TO_TICKS(1));
    } while (!(irq&0x33));
    wr(FRAMING,0);
    if (irq&1u) return 0;
    if (rd(ERROR_REG)&0x1fu) return -1;
    unsigned len=rd(FIFO_LEN);
    if (!len || len>cap || (rd(CONTROL)&7u)) return -1;
    for (unsigned i=0;i<len;++i) rx[i]=rd(FIFO_DATA);
    return bus_fault?-1:(int)len;
}

int reader_poll(TrUid *out) {
    bus_fault=false;
    uint8_t tx[9]={0x52},rx[8]={0};
    int n=transceive(tx,1,7,rx,sizeof(rx));
    if (!n) return 0;
    if (n!=2) return -1;
    TrUid id={0};
    for (unsigned level=0;level<3;level++) {
        tx[0]=(uint8_t)(0x93u+2u*level);tx[1]=0x20;
        n=transceive(tx,2,0,rx,sizeof(rx));
        if (n!=5 || (rx[0]^rx[1]^rx[2]^rx[3])!=rx[4]) return -1;
        tx[1]=0x70;
        memcpy(tx+2,rx,5);
        append_crc(tx,7);
        n=transceive(tx,9,0,rx,sizeof(rx));
        if (n!=3) return -1;
        uint8_t check[3]={rx[0],0,0};
        append_crc(check,1);
        if (memcmp(check,rx,3)) return -1;
        bool more=(rx[0]&4u)!=0;
        if (more && (tx[2]!=0x88||level==2)) return -1;
        unsigned count=more?3u:4u;
        if (id.n+count>sizeof(id.b)) return -1;
        memcpy(id.b+id.n,tx+(more?3:2),count);
        id.n=(uint8_t)(id.n+count);
        if (!more) {
            tx[0]=0x50;tx[1]=0;append_crc(tx,2);
            (void)transceive(tx,4,0,rx,sizeof(rx)); /* Silence is expected after HALT. */
            *out=id;
            return 1;
        }
    }
    return -1;
}
