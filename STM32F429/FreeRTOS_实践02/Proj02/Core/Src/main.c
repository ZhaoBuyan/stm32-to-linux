/**
 ******************************************************************************
 * @file    main.c
 * @brief   基于 FreeRTOS 的实时距离监测与报警终端
 *
 * 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
 *
 * 功能对照（题目第四节）：
 *   F01 距离采集    MeasureTask 每 200ms 触发一次超声波
 *   F02 数据显示    ApplicationTask 刷 OLED（距离 / 等级 / 声音开关 / 计数）
 *   F03 分级报警    >50cm 绿；20~50 黄+间歇；<=20 红+快速间歇；故障蓝/红闪
 *   F04 按键控制    KEY1 开关声音报警
 *   F05 系统心跳    HeartbeatTask 每 100ms 翻转蓝灯
 *   F06 串口输出    每 500ms 一行，含距离、等级、异常信息
 *   F07 超时处理    等信号量 40ms 超时 -> 标记无效，其他任务照常运行
 *
 * ============================ 启动顺序 ============================
 *
 *  main()
 *    ├─ HAL_Init()                 复位外设；HAL 时基装到 TIM6
 *    ├─ SystemClock_Config()       HSE 25M -> PLL -> 180MHz
 *    ├─ App_SharedInit()           ★ 先建互斥量和二值信号量
 *    │                                （必须在 TIM3 中断使能之前，否则 ISR 释放时句柄还是空）
 *    ├─ MX_GPIO_Init()             板载 LED + KEY1
 *    ├─ MX_I2C1_Init()             PB6/PB7，给 OLED
 *    ├─ Bsp_DelayInit() + Hcsr04_Init()   TRIG/BEEP 引脚 + TIM3 输入捕获（开始捕获）
 *    ├─ MX_USART1_UART_Init()      115200
 *    ├─ OLED_Init()
 *    ├─ MX_FREERTOS_Init()         ★ 创建 3 个任务
 *    └─ osKernelStart()            ★ 启动调度器，不返回
 ******************************************************************************
 */
#include "main.h"
#include "cmsis_os.h"

#include "app_shared.h"
#include "bsp_pins.h"
#include "hcsr04.h"
#include "oled.h"

#include <stdio.h>

/* ============================================================================
 * 句柄
 * ========================================================================== */
I2C_HandleTypeDef  hi2c1;
UART_HandleTypeDef huart1;

/* ============================================================================
 * 函数声明
 * ========================================================================== */
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_USART1_UART_Init(void);

/* 定义在 freertos.c 里。
 * ⚠️ 不要为它建一个叫 freertos.h 的头文件：Windows 文件名不区分大小写，
 *    会顶掉内核的 FreeRTOS.h。 */
void MX_FREERTOS_Init(void);

/* ============================================================================
 * 主函数
 * ========================================================================== */
int main(void)
{
  HAL_Init();                 /* 时基 -> TIM6（SysTick 归 FreeRTOS） */
  SystemClock_Config();       /* HSE 25MHz -> 180MHz */

  App_SharedInit();           /* ★ 互斥量 + 二值信号量，必须最早 */

  MX_GPIO_Init();
  MX_I2C1_Init();

  Bsp_DelayInit();
  Hcsr04_Init();              /* TRIG/BEEP 引脚 + TIM3 捕获，开始等回波 */

  MX_USART1_UART_Init();

  OLED_Init();                /* 依赖 hi2c1，必须在 I2C 初始化之后 */
  OLED_CLS();
  OLED_ShowStr(0, 0, "Distance Monitor", OLED_SIZE_6X8);
  OLED_ShowStr(0, 1, "FreeRTOS v1.0", OLED_SIZE_6X8);

  MX_FREERTOS_Init();         /* 创建 3 个任务 */
  osKernelStart();            /* 启动调度器，从此不返回 */

  Error_Handler();
}

/* ============================================================================
 * 时钟：HSE 25MHz -> PLL(M=15,N=216,P=2,Q=4) -> 180MHz
 *   APB1 = 45MHz（定时器时钟 x2 = 90MHz，TIM3 就是用的这个）
 *   APB2 = 90MHz
 * ========================================================================== */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState       = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState   = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM       = 15;
  RCC_OscInitStruct.PLL.PLLN       = 216;
  RCC_OscInitStruct.PLL.PLLP       = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ       = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK   | RCC_CLOCKTYPE_SYSCLK |
                                     RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ============================================================================
 * GPIO：板载 RGB LED（共阳，低电平亮）+ KEY1（下拉，按下为高）
 * ========================================================================== */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* LED 先全灭 */
  HAL_GPIO_WritePin(GPIOH, LED_R_PIN | LED_G_PIN | LED_B_PIN, GPIO_PIN_SET);

  GPIO_InitStruct.Pin   = LED_R_PIN | LED_G_PIN | LED_B_PIN;
  GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull  = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);

  /* KEY1：内部下拉，按下为高 */
  GPIO_InitStruct.Pin  = KEY_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLDOWN;
  HAL_GPIO_Init(KEY_PORT, &GPIO_InitStruct);
}

/* ============================================================================
 * I2C1：PB6 = SCL，PB7 = SDA（引脚配置在 HAL_I2C_MspInit 里）
 * ========================================================================== */
static void MX_I2C1_Init(void)
{
  hi2c1.Instance             = I2C1;
  hi2c1.Init.ClockSpeed      = 400000;      /* 400 kHz 快速模式，OLED 刷得快 */
  hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1     = 0;
  hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2     = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ============================================================================
 * USART1：115200 8N1，PA9 = TX，PA10 = RX
 * ========================================================================== */
static void MX_USART1_UART_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_USART1_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  GPIO_InitStruct.Pin       = GPIO_PIN_9 | GPIO_PIN_10;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull      = GPIO_PULLUP;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  huart1.Instance          = USART1;
  huart1.Init.BaudRate     = 115200;
  huart1.Init.WordLength   = UART_WORDLENGTH_8B;
  huart1.Init.StopBits     = UART_STOPBITS_1;
  huart1.Init.Parity       = UART_PARITY_NONE;
  huart1.Init.Mode         = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ============================================================================
 * 错误处理
 * ========================================================================== */
void Error_Handler(void)
{
  __disable_irq();
  for (;;) { }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  (void)file;
  (void)line;
  for (;;) { }
}
#endif

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
