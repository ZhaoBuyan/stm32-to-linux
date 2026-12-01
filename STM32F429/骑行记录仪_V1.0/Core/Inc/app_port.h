/**
 * @file    app_port.h
 * @brief   Board initialisation and STM32 platform instance.
 */
#ifndef APP_PORT_H
#define APP_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Clocks, GPIO, UART, I2C, SPI, ADC, RTC, DMA. */
void board_init(void);

const platform_t *board_platform(void);

/** Blocking console write, used for log lines and protocol frames. */
void board_console_write(const uint8_t *data, uint16_t len);

/** Poll: move received GNSS bytes into the application ring buffer. */
void board_gps_pump(void);

/** Feed callback installed by main.c. */
void board_set_gps_sink(void (*sink)(const uint8_t *data, uint16_t len, void *ctx), void *ctx);
void board_set_pc_sink(void (*sink)(const uint8_t *data, uint16_t len, void *ctx), void *ctx);

void board_gps_pump(void);
void board_pc_pump(void);

/** Tell the platform that the SDRAM framebuffer is usable. */
void board_set_lcd_ready(bool ready);

/** Low-level JEDEC probe with separate TX/RX (bring-up diagnostics). */
void board_spi_flash_probe(uint8_t id[3], int *tx_status, int *rx_status);

/** I2C presence probe (bring-up diagnostics). */
bool board_i2c_probe(uint8_t addr7);

/** Called by the UART callbacks. */
void board_on_gnss_dma(const uint8_t *data, uint16_t len);
void board_on_pc_byte(void);

/** Set/clear the status LED and buzzer. */
void board_led(bool on);
void board_beep(uint16_t ms);

#ifdef __cplusplus
}
#endif

#endif /* APP_PORT_H */
