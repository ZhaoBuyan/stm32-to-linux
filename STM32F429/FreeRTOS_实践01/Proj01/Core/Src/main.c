/**
 ******************************************************************************
 * @file    main.c
 * @brief   工程实践01：FreeRTOS 工程构建与基础应用
 *
 * 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
 * 功能：LED_Task 每 500ms 翻转红灯，UART_Task 每 1000ms 串口打印运行次数
 *
 * ============================ 启动流程（作业要画的流程图） ============================
 *
 *   main()
 *     ├─ HAL_Init()              复位外设、把时基换成 TIM6
 *     ├─ SystemClock_Config()    HSE 25M -> PLL -> 180MHz
 *     ├─ MX_GPIO_Init()          PH10/11/12 设成输出
 *     ├─ MX_USART1_UART_Init()   115200 8N1，PA9=TX / PA10=RX
 *     ├─ MX_FREERTOS_Init()      ★ 任务在这里创建（只是登记，还没跑）
 *     └─ osKernelStart()         ★ 启动调度器，**从此不返回**
 *
 * ⚠️ 时基必须用 TIM6，不能用 SysTick —— SysTick 归 FreeRTOS 做节拍。
 *    见 stm32f4xx_hal_timebase_tim.c
 ******************************************************************************
 */
#include "main.h"
#include "cmsis_os.h"

#include <stdio.h>

/* ============================================================================
 * 句柄
 * ========================================================================== */
UART_HandleTypeDef huart1;

/* ============================================================================
 * 函数声明
 * ========================================================================== */
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);

/* 定义在 freertos.c 里。
 * ⚠️ 不要为它建一个叫 freertos.h 的头文件：Windows 文件名不区分大小写，
 *    会顶掉内核的 FreeRTOS.h，报 "include FreeRTOS.h must appear before task.h"。 */
void MX_FREERTOS_Init(void);

/* ============================================================================
 * 主函数
 * ========================================================================== */
int main(void)
{
  /* ① HAL 初始化：内部调用 HAL_InitTick()，把时基设成 TIM6 */
  HAL_Init();

  /* ② 时钟：HSE 25MHz -> 180MHz */
  SystemClock_Config();

  /* ③ 外设 */
  MX_GPIO_Init();
  MX_USART1_UART_Init();

  /* ④ ★ 创建任务（LED_Task / UART_Task） */
  MX_FREERTOS_Init();

  /* ⑤ ★ 启动调度器。这一句不会返回 */
  osKernelStart();

  /* 只有调度器启动失败（堆不够等）才会走到这里 */
  Error_Handler();
}

/* ============================================================================
 * 时钟配置
 *
 *   HSE 25 MHz
 *     -> PLL: M=15  N=216  P=2  Q=4
 *        VCO 输入 = 25/15   = 1.667 MHz   （必须在 1~2 MHz）
 *        VCO 输出 = 1.667*216 = 360 MHz
 *        SYSCLK   = 360/2   = 180 MHz
 *        PLL48    = 360/4   = 90 MHz
 *     -> AHB   = 180 MHz (/1)
 *     -> APB1  = 45 MHz  (/4)   ← 定时器时钟 ×2 = 90MHz
 *     -> APB2  = 90 MHz  (/2)
 * ========================================================================== */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /* 电压调节器调到 Scale 1（180MHz 必须） */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /* HSE + PLL */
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

  /* AHB / APB 分频 + Flash 等待周期 */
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
 * GPIO：PH10/PH11/PH12 = RGB LED（共阳极，低电平亮）
 * ========================================================================== */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* 上电先全部熄灭（拉高） */
  HAL_GPIO_WritePin(GPIOH, GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12, GPIO_PIN_SET);

  GPIO_InitStruct.Pin   = GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12;
  GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull  = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOH, &GPIO_InitStruct);
}

/* ============================================================================
 * USART1：115200 8N1，PA9 = TX，PA10 = RX（板载 CH340，插 USB 就有 COM 口）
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
 * 错误处理：停在这里等调试器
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
