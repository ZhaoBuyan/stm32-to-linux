#ifndef TRACE_BOARD_H
#define TRACE_BOARD_H
#include "model.h"
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"

#if defined(TRACE_STOCK) == defined(TRACE_REVB)
#error "Select exactly one board configuration: TRACE_STOCK or TRACE_REVB"
#endif
#if defined(TRACE_STOCK)
#define BOARD_STOCK 1
#define BOARD_NAME "Wildfire V2"
#else
#define BOARD_STOCK 0
#define BOARD_NAME "Trace429 B"
#endif

extern ADC_HandleTypeDef hadc1;
extern SPI_HandleTypeDef hspi1,hspi5;
extern I2C_HandleTypeDef hi2c1,hi2c2;
extern UART_HandleTypeDef huart1,huart3,huart6;
extern TIM_HandleTypeDef htim2,htim5;
enum { COM_DEBUG, COM_GPS, COM_WIFI, COM_COUNT };
void board_early(void);
bool board_clock_start(void);
uint32_t board_us(void);
bool board_password(char pass[13]);
void board_outputs(bool red,bool green,bool blue,bool buzz);
void board_serial_start(void);
void board_irq_uart(unsigned channel);
uint32_t board_uart_errors(void);
int board_get(unsigned channel);
bool board_send(unsigned channel,const void *data,size_t n);
bool imu_probe(void);
TrAcc imu_sample(void);
int16_t light_sample(void);
bool dht_read(int16_t *temp,int16_t *rh);
bool nor_open(JrIo *out,uint32_t *jedec);
bool reader_init(void);
int reader_poll(TrUid *card);
bool screen_init(void);
bool screen_draw(const TrStatus *live,const TrCatalog *history,unsigned page,
                 const char *ssid,const char *password);
#endif
