/**
 * @file    bsp_board.h
 * @brief   Board configuration for the 野火 STM32F429 挑战者 V2.1 + 7" RGB panel.
 *
 * Sources (verified):
 *  - 野火_F429挑战者_核心板_原理图_V2.1.pdf (B2B connector CN1: MCU port <-> net)
 *  - 野火_F429_F767_H743挑战者_底板_原理图_V2.0_2024.pdf (CN1/CN2, LCD J1, LVDS J31)
 *  - 野火F429挑战者V2开发板_IO分配表.xlsx (板载功能互斥说明)
 *  - 7" panel: EBF410258 (800x480 RGB, GT911 touch), module SCH EBF410258V1R0
 *  - reference LCD/SDRAM init: 2-配套程序_接线说明/.../F429_V2/User/{lcd,sdram}
 */
#ifndef BSP_BOARD_H
#define BSP_BOARD_H

#include "stm32f4xx_hal.h"

/* LCD: 野火 7 寸电容 RGB 屏 EBF410258, 800x480, RGB565 layer. */
#ifndef BOARD_LCD_ENABLE
#define BOARD_LCD_ENABLE 1
#endif

/* 1: show red/green/blue bars for 1.5 s after LTDC init (bring-up aid). */
#ifndef LCD_BOOT_TEST
#define LCD_BOOT_TEST 0
#endif

#define LCD_WIDTH 800U
#define LCD_HEIGHT 480U

#define SDRAM_BASE_ADDR 0xD0000000UL
#define SDRAM_SIZE_BYTES 0x02000000UL /* W9825G6KH, 32 MiB */

#define LCD_FRAMEBUFFER_ADDR SDRAM_BASE_ADDR
#define LCD_FB0_ADDR ((uint32_t)SDRAM_BASE_ADDR)
#define LCD_FB1_ADDR ((uint32_t)SDRAM_BASE_ADDR + 0x00100000UL)
#define LCD_FRAME_BYTES (LCD_WIDTH * LCD_HEIGHT * 2U)

/* Panel timing, 7" EBF410258 (vendor bsp_lcd.c, RGB565 33 MHz). */
#define LCD_HSW 1U
#define LCD_HBP 46U
#define LCD_HFP 22U
#define LCD_VSW 1U
#define LCD_VBP 23U
#define LCD_VFP 22U
#define LCD_PIXEL_CLOCK_HZ 33333333UL

/* Panel control */
#define LCD_BL_PORT GPIOD
#define LCD_BL_PIN GPIO_PIN_7
#define LCD_DISP_PORT GPIOD
#define LCD_DISP_PIN GPIO_PIN_4

/* Touch controller (GT911/GT615): I2C2 PH4/PH5, INT PD12, RST PD13 (not used yet) */
#define TOUCH_SCL_PORT GPIOH
#define TOUCH_SCL_PIN GPIO_PIN_4
#define TOUCH_SDA_PORT GPIOH
#define TOUCH_SDA_PIN GPIO_PIN_5
#define TOUCH_INT_PORT GPIOD
#define TOUCH_INT_PIN GPIO_PIN_12
#define TOUCH_RST_PORT GPIOD
#define TOUCH_RST_PIN GPIO_PIN_13

/* MPU6050 on the base board: I2C1 PB6/PB7, INT PI1. */
#define MPU_INT_PORT GPIOI
#define MPU_INT_PIN GPIO_PIN_1

/* EC11: external module on the EBF-Module header (PC2/PC3/PC6). */
#define EC11_A_PORT GPIOC
#define EC11_A_PIN GPIO_PIN_2
#define EC11_B_PORT GPIOC
#define EC11_B_PIN GPIO_PIN_3
#define EC11_SW_PORT GPIOC
#define EC11_SW_PIN GPIO_PIN_6

/* DHT11 on the base board: PE2. */
#define DHT11_PORT GPIOE
#define DHT11_PIN GPIO_PIN_2

/* On-board keys, usable as fallback input. */
#define KEY1_PORT GPIOA
#define KEY1_PIN GPIO_PIN_0
#define KEY2_PORT GPIOC
#define KEY2_PIN GPIO_PIN_13

#define LED_PORT GPIOH
#define LED_PIN GPIO_PIN_10
#define BUZZER_PORT GPIOI
#define BUZZER_PIN GPIO_PIN_11

/* W25Q256 on SPI5 */
#define FLASH_CS_PORT GPIOF
#define FLASH_CS_PIN GPIO_PIN_6

/* Photoresistor: external module on PA4 (ADC1_IN4). The V2 base board's own
 * ambient light sensor is an I2C AP3216C, not wired to this ADC channel. */
#define LIGHT_ADC_CHANNEL 4U

/* GPS ebf410198 on USART3: PB10 TX, PB11 RX (free with the LCD enabled). */
#define GNSS_UART_HANDLE huart3
#define GNSS_BAUDRATE 9600U

#define BOARD_FW_NAME "BikeComputer"
#define BOARD_FW_VERSION "1.0.0"

#endif /* BSP_BOARD_H */
