/**
 ******************************************************************************
 * @file    bsp_pins.h
 * @brief   本工程用到的全部引脚，集中在这里，改接线只改这一处
 *
 * 硬件基线：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
 *
 * ============================ 接线表 ============================
 *
 *  【超声波 HC-SR04】注意模块是 5V 供电
 *    VCC  -> 5V
 *    GND  -> GND
 *    TRIG -> PB0        （GPIO 输出，发 10us 高电平触发）
 *    ECHO -> PB1        （TIM3_CH4 输入捕获，测回波高电平宽度）
 *
 *    ⚠️ HC-SR04 的 ECHO 是 5V 输出。F429 大部分 GPIO 是 5V 容忍（FT）的，
 *       PB1 为 FT 引脚，可以直接接。**不建议**接在非 FT 引脚上。
 *       如果被识别成 3.3V 器件或不确定，串一个 1k + 2k 分压更保险。
 *
 *  【有源蜂鸣器模块】（3 线：VCC/GND/IO）
 *    VCC  -> 3.3V 或 5V（按模块）
 *    GND  -> GND
 *    IO   -> PB2        （高电平响）
 *
 *    为什么用外接模块而不是板载蜂鸣器：
 *      板载蜂鸣器在原理图上由三极管驱动（第 10 页 BUZZER + R26/RA1），
 *      但 MCU 侧的网络标号无法从 PDF 里可靠提取，猜错就完全没反应。
 *      外接模块接线确定、效果确定，答辩时也更好演示。
 *      如果你确认了板载引脚，把 BEEP_PORT / BEEP_PIN 改过来即可。
 *
 *  【OLED 0.96" SSD1306（I2C）】
 *    SCL -> PB6
 *    SDA -> PB7
 *    VCC -> 3.3V, GND -> GND
 *    （和 I2C_test 工程用的是同一套引脚和驱动）
 *
 *  【板载资源】
 *    KEY1   PA0    输入下拉，按下为高   —— 用来开关声音报警
 *    LED    PH10   红  ┐
 *           PH11   绿  ├ 共阳极，**低电平点亮**
 *           PH12   蓝  ┘
 *    USART1 PA9=TX / PA10=RX   115200-8-N-1（板载 CH340，插 USB 就是 COM 口）
 *    TIM6          HAL 时基（SysTick 归 FreeRTOS）
 ******************************************************************************
 */
#ifndef __BSP_PINS_H
#define __BSP_PINS_H

#include "main.h"

/* ---------------- 超声波 HC-SR04 ---------------- */
#define TRIG_PORT           GPIOB
#define TRIG_PIN            GPIO_PIN_0

#define ECHO_PORT           GPIOB
#define ECHO_PIN            GPIO_PIN_1
/* ECHO 必须接在 TIM3_CH4 上，PB1 正好是 TIM3_CH4（AF2） */

/* ---------------- 有源蜂鸣器 ---------------- */
#define BEEP_PORT           GPIOB
#define BEEP_PIN            GPIO_PIN_2
#define BEEP_ON()           HAL_GPIO_WritePin(BEEP_PORT, BEEP_PIN, GPIO_PIN_SET)
#define BEEP_OFF()          HAL_GPIO_WritePin(BEEP_PORT, BEEP_PIN, GPIO_PIN_RESET)

/* ---------------- 板载 RGB LED（共阳，低电平亮）---------------- */
#define LED_R_PORT          GPIOH
#define LED_R_PIN           GPIO_PIN_10
#define LED_G_PORT          GPIOH
#define LED_G_PIN           GPIO_PIN_11
#define LED_B_PORT          GPIOH
#define LED_B_PIN           GPIO_PIN_12

#define LED_ON(port, pin)   HAL_GPIO_WritePin((port), (pin), GPIO_PIN_RESET)
#define LED_OFF(port, pin)  HAL_GPIO_WritePin((port), (pin), GPIO_PIN_SET)

/* ---------------- 按键 ---------------- */
#define KEY_PORT            GPIOA
#define KEY_PIN             GPIO_PIN_0

/* ---------------- 报警阈值（单位 cm）----------------
 * 题目允许按实测环境调整。HC-SR04 在 20~200cm 范围内比较准。 */
#define DIST_FAR_CM         50u     /* >50     绿，不报警 */
#define DIST_NEAR_CM        20u     /* 20~50    黄，间歇报警 */
                                    /* <=20     红，快速间歇报警 */

/* 超时阈值：一次测距最多等多久（ms）。
 * HC-SR04 最远测 4m，回波约 24ms，留余量取 40ms。 */
#define ECHO_TIMEOUT_MS     40u

#endif /* __BSP_PINS_H */
