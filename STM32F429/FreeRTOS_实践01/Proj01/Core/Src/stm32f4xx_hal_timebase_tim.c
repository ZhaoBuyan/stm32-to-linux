/**
 ******************************************************************************
 * @file    stm32f4xx_hal_timebase_tim.c
 * @brief   用 TIM6 做 HAL 时基（因为 SysTick 被 FreeRTOS 占用了）
 *
 * ============================ 为什么必须有这个文件 ============================
 *
 * HAL 需要"1ms 走一次的计数器"来实现 HAL_Delay() 和内部超时判断。
 * 默认它用 SysTick 中断做这件事。
 *
 * 但 FreeRTOS 的节拍也是 SysTick —— 两边抢同一个中断：
 *
 *   - 如果 HAL 也挂在 SysTick 上，FreeRTOS 的 port 层会接管整个 SysTick 中断，
 *     HAL 的 uwTick 就不再增加 → HAL_Delay() 永远等下去（死循环）
 *   - 反过来如果 HAL 抢回去，FreeRTOS 就不调度了
 *
 * 所以 CubeMX 里的标准做法是：SYS → Timebase Source 改成 TIM6，
 * 让 HAL 用 TIM6 做时基，SysTick 让给 FreeRTOS。
 *
 * ⚠️ 这也是"实验 03：把 osDelay 换成 HAL_Delay"能正常跑起来的前提。
 *    如果时基没改，那个实验会直接把板子卡死。
 ******************************************************************************
 */
#include "main.h"
#include "stm32f4xx_hal.h"

TIM_HandleTypeDef htim6;

/**
  * @brief  把 HAL 的时基改成 TIM6
  * @note   这个函数覆盖了 HAL 里的弱定义 __weak HAL_InitTick()
  */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
  RCC_ClkInitTypeDef    clkconfig;
  uint32_t              uwTimclock = 0U;
  uint32_t              uwPrescalerValue = 0U;
  uint32_t              pFLatency;

  /* 使能 TIM6 时钟 */
  __HAL_RCC_TIM6_CLK_ENABLE();

  /* 算出 TIM6 的输入时钟（APB1 定时器时钟） */
  HAL_RCC_GetClockConfig(&clkconfig, &pFLatency);

  uwTimclock = HAL_RCC_GetPCLK1Freq();
  if (clkconfig.APB1CLKDivider != RCC_HCLK_DIV1)
  {
    uwTimclock *= 2U;                 /* APB1 分频不为 1 时定时器时钟 ×2 */
  }

  /* 45MHz × 2 = 90MHz；90MHz / (89+1) = 1MHz，再每 1000 次溢出 = 1ms */
  uwPrescalerValue = (uint32_t)((uwTimclock / 1000000U) - 1U);

  htim6.Instance          = TIM6;
  htim6.Init.Period       = (1000000U / 1000U) - 1U;   /* 1000 - 1 */
  htim6.Init.Prescaler    = uwPrescalerValue;
  htim6.Init.ClockDivision = 0;
  htim6.Init.CounterMode  = TIM_COUNTERMODE_UP;
  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

  if (HAL_TIM_Base_Init(&htim6) != HAL_OK)
  {
    return HAL_ERROR;
  }

  /* 优先级必须 >= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，
   * 否则 HAL_Delay 和 FreeRTOS 临界区会打架 */
  /* 固定用最低优先级 15。
   * 原因：FreeRTOS 要求会改动内核状态的中断，优先级数值必须 >= 5。
   * CubeMX 给时基默认生成 0，在裸机工程没问题，但在 RTOS 里偏高，
   * 会抢在调度器临界区之前执行。时基本身不调 RTOS API，调低更安全，
   * 也符合 ST 的 RTOS 工程惯例。 */
  (void)TickPriority;
  HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 15U, 0U);
  uwTickPrio = 15U;

  HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);

  return HAL_TIM_Base_Start_IT(&htim6);
}

/**
  * @brief  关闭 TIM6 时基（HAL_SuspendTick 会调它）
  */
void HAL_SuspendTick(void)
{
  __HAL_TIM_DISABLE_IT(&htim6, TIM_IT_UPDATE);
}

/**
  * @brief  恢复 TIM6 时基
  */
void HAL_ResumeTick(void)
{
  __HAL_TIM_ENABLE_IT(&htim6, TIM_IT_UPDATE);
}

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
/**
  * @brief  TIM6 更新中断回调 —— 让 HAL 的 uwTick 每 1ms 加一
  *
  * ⚠️ 这个函数不能少！
  *   HAL 库自带的 HAL_TIM_PeriodElapsedCallback 是 __weak 的空实现。
  *   如果不在这里覆盖它，uwTick 永远不会变，HAL_Delay() 会死等，
  *   程序在 main() 里就卡死了（比如 Ap3216c_Init 里的 HAL_Delay(20)）。
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
}
