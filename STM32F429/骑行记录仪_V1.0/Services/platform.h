/**
 * @file    platform.h
 * @brief   Hardware access used by the application.
 *
 * Every driver talks to the outside world through this table, so the whole
 * application layer can run on a PC against a fake implementation (Tests/).
 * The STM32 implementation lives in Core/Src/app_port.c.
 */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Logical pins; mapping to MCU ports is done in Core/Src/bsp_pins.c. */
typedef enum {
    PIN_EC11_A = 0,
    PIN_EC11_B,
    PIN_EC11_SW,
    PIN_DHT11,
    PIN_LED_STATUS,
    PIN_BUZZER,
    PIN_LCD_BACKLIGHT,
    PIN_FLASH_CS,
    PIN_MPU_INT,
    PIN_KEY1,
    PIN_KEY2,
    PIN_COUNT
} bsp_pin_t;

typedef struct {
    /* ---- time and scheduling ---- */
    uint32_t (*now_ms)(void);
    void     (*delay_us)(uint32_t us);
    void     (*delay_ms)(uint32_t ms);

    /* ---- serial ---- */
    void (*uart_console_tx)(const uint8_t *data, uint16_t len); /**< PC protocol / log UART */
    void (*log)(const char *text);

    /* ---- buses ---- */
    bool (*i2c_write)(uint8_t addr7, const uint8_t *data, uint16_t len, uint32_t timeout_ms);
    bool (*i2c_read)(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t len, uint32_t timeout_ms);
    bool (*spi_transfer)(const uint8_t *tx, uint8_t *rx, uint16_t len);

    /* ---- analog / GPIO ---- */
    bool (*adc_read_raw)(uint8_t channel, uint16_t *raw);
    void (*gpio_write)(bsp_pin_t pin, bool level);
    bool (*gpio_read)(bsp_pin_t pin);

    /* ---- real time clock ---- */
    uint32_t (*rtc_get_epoch)(void);
    bool     (*rtc_set_epoch)(uint32_t epoch);

    /* ---- display ---- */
    uint16_t *(*lcd_framebuffer)(void); /**< RGB565, LCD_WIDTH * LCD_HEIGHT */
    void (*lcd_present)(void);          /**< optional cache clean / vsync wait */

    /* ---- critical sections ---- */
    void (*enter_critical)(void);
    void (*exit_critical)(void);
} platform_t;

/** Default STM32F429 platform instance (defined in Core/Src/app_port.c). */
extern const platform_t *platform_stm32(void);

#ifdef __cplusplus
}
#endif

#endif /* PLATFORM_H */
