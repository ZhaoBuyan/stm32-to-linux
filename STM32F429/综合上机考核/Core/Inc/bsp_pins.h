/**
 ******************************************************************************
 * @file    bsp_pins.h
 * @brief   综合上机考核 —— 全部引脚与固定参数
 *
 * 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
 * 考核任务书：基于 FreeRTOS 的双通道数据采集与阈值报警系统
 *
 * 通道 A：板载电位器 PC3 -> ADC1_IN13，原始值 0~4095，阈值 2048，200ms 采集
 * 通道 B：AP3216C 光照 -> I2C1 (PB6 SCL / PB7 SDA)，原始计数 0~65535，
 *         阈值 1000，500ms 采集
 * RGB LED：PH10 红 / PH11 绿 / PH12 蓝，共阳极，低电平亮
 * KEY1：PA0，内部下拉，按下为高 —— 一次禁用/启用报警
 * USART1：PA9 TX / PA10 RX，115200-8-N-1，每 500ms 输出一行
 * TIM6：HAL 时基（SysTick 归 FreeRTOS）
 ******************************************************************************
 */
#ifndef __BSP_PINS_H
#define __BSP_PINS_H

#include "main.h"

/* ---------------- 通道 A：电位器 ADC ----------------
 * PC3 在 F429 上是 ADC123_IN13，这里用 ADC1 的通道 13 */
#define POT_ADC_INSTANCE    ADC1
#define POT_ADC_CHANNEL     ADC_CHANNEL_13

/* ---------------- 通道 B：AP3216C 光照 ---------------- */
#define AP3216C_I2C         hi2c1
#define AP3216C_I2C_7ADDR   0x1EU

/* ---------------- 阈值（固定常量，考核要求不允许运行时配置）---------------- */
#define THRESH_A            2048u
#define THRESH_B            1000u

/* ---------------- RGB LED（共阳，低电平亮）---------------- */
#define LED_R_PORT          GPIOH
#define LED_R_PIN           GPIO_PIN_10
#define LED_G_PORT          GPIOH
#define LED_G_PIN           GPIO_PIN_11
#define LED_B_PORT          GPIOH
#define LED_B_PIN           GPIO_PIN_12

#define LED_ON(port, pin)   HAL_GPIO_WritePin((port), (pin), GPIO_PIN_RESET)
#define LED_OFF(port, pin)  HAL_GPIO_WritePin((port), (pin), GPIO_PIN_SET)

/* ---------------- KEY1 ---------------- */
#define KEY_PORT            GPIOA
#define KEY_PIN             GPIO_PIN_0

/* ---------------- 周期 ---------------- */
#define PERIOD_A_MS         200u
#define PERIOD_B_MS         500u
#define PERIOD_OUT_MS       500u
#define ALARM_DELAY_MS      3000u

#endif /* __BSP_PINS_H */
