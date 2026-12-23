/**
 ******************************************************************************
 * @file    main.c
 * @brief   综合上机考核：基于 FreeRTOS 的双通道数据采集与阈值报警系统
 *
 * 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
 *
 * 任务书要点（对照）：
 *   通道 A  电位器 PC3 -> ADC1_IN13，0~4095，阈值 2048，200ms 采集
 *   通道 B  AP3216C（I2C1 0x1E），0~65535，阈值 1000，500ms 采集
 *   LED     红 PH10 / 绿 PH11 / 蓝 PH12（共阳，低电平亮）
 *   KEY1    PA0（下拉，按下为高）—— 禁用/启用报警
 *   USART1  PA9 TX / PA10 RX，115200-8-N-1，每 500ms 输出 DATA 行
 *   TIM6    HAL 时基（SysTick 归 FreeRTOS）
 *
 * 启动顺序：
 *   HAL_Init -> 时钟 -> GPIO -> I2C1 -> USART1 -> ADC -> AP3216C
 *   -> MX_FREERTOS_Init（建队列/事件组/定时器/4个任务）-> osKernelStart
 ******************************************************************************
 */
#include "main.h"
#include "cmsis_os.h"

#include "bsp_pins.h"
#include "adc_pot.h"
#include "ap3216c.h"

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
void MX_FREERTOS_Init(void);

/* ============================================================================
 * 主函数
 * ========================================================================== */
int main(void)
{
  HAL_Init();                 /* 时基 -> TIM6 */
  SystemClock_Config();       /* HSE 25MHz -> 180MHz */

  MX_GPIO_Init();
  MX_I2C1_Init();
  MX_USART1_UART_Init();

  Pot_Init();                 /* ADC1 + PC3 */
  Ap3216c_Init();             /* I2C1 0x1E，ALS+PS+IR 模式 */

  MX_FREERTOS_Init();         /* 创建队列/事件组/定时器/4个任务 */
  osKernelStart();            /* 启动调度器，从此不返回 */

  Error_Handler();
}

/* ============================================================================
 * 时钟：HSE 25MHz -> PLL(15,216,2,4) -> 180MHz
 *   APB1 = 45MHz，APB2 = 90MHz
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
 * GPIO：RGB LED（PH10/11/12，先全灭）+ KEY1（PA0，下拉）
 * ========================================================================== */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  HAL_GPIO_WritePin(GPIOH, LED_R_PIN | LED_G_PIN | LED_B_PIN, GPIO_PIN_SET);

  GPIO_InitStruct.Pin   = LED_R_PIN | LED_G_PIN | LED_B_PIN;
  GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull  = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);

  GPIO_InitStruct.Pin  = KEY_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLDOWN;
  HAL_GPIO_Init(KEY_PORT, &GPIO_InitStruct);
}

/* ============================================================================
 * I2C1：PB6 SCL / PB7 SDA（MSP 里已经配好引脚和时钟）
 * ========================================================================== */
static void MX_I2C1_Init(void)
{
  hi2c1.Instance             = I2C1;
  hi2c1.Init.ClockSpeed      = 400000;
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
 * USART1：PA9 TX / PA10 RX，115200 8N1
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
