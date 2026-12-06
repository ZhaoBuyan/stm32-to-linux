/**
 ******************************************************************************
 * @file    stm32f4xx_it.c
 * @brief   中断服务程序
 *
 * ============================ 与裸机工程的关键区别 ============================
 *
 * 这个文件里**没有** SVC_Handler / PendSV_Handler / SysTick_Handler。
 *
 * 因为 FreeRTOS 移植层（port.c）要接管这三个异常：
 *   SVC      -> vPortSVCHandler       启动第一个任务
 *   PendSV   -> xPortPendSVHandler    任务上下文切换
 *   SysTick  -> xPortSysTickHandler   系统节拍（1ms）
 *
 * 它们通过 FreeRTOSConfig.h 里的三行 #define 映射到 startup 向量表里的名字：
 *   #define vPortSVCHandler     SVC_Handler
 *   #define xPortPendSVHandler  PendSV_Handler
 *   #define xPortSysTickHandler SysTick_Handler
 *
 * ⚠️ 所以这里**绝对不能**再定义这三个函数，否则链接时报重复定义。
 *    （这也是裸机工程改造成 FreeRTOS 时最常见的第一个错误）
 ******************************************************************************
 */
#include "main.h"
#include "stm32f4xx_it.h"

/* TIM6 做 HAL 时基，句柄在 stm32f4xx_hal_timebase_tim.c 里定义 */
extern TIM_HandleTypeDef htim6;

/* TIM3 做超声波回波捕获，句柄在 hcsr04.c 里定义 */
extern TIM_HandleTypeDef htim3;

/* ============================================================================
 * Cortex-M4 内核异常
 * ========================================================================== */
void NMI_Handler(void)
{
  while (1) { }
}

void HardFault_Handler(void)
{
  while (1) { }
}

void MemManage_Handler(void)
{
  while (1) { }
}

void BusFault_Handler(void)
{
  while (1) { }
}

void UsageFault_Handler(void)
{
  while (1) { }
}

void DebugMon_Handler(void)
{
  while (1) { }
}

/* ============================================================================
 * 外设中断
 * ========================================================================== */

/**
  * @brief  TIM6 更新中断 —— HAL 的 1ms 时基
  * @note   HAL_Delay() 靠它递增 uwTick
  */
void TIM6_DAC_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim6);
}

/**
  * @brief  TIM3 中断 —— 超声波回波捕获
  * @note   HAL_TIM_IRQHandler 会转发到 hcsr04.c 里的
  *         HAL_TIM_IC_CaptureCallback，那里释放二值信号量。
  *
  *         ⚠️ 这个中断的 NVIC 优先级必须 >= 5
  *            （configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY），
  *            因为 ISR 里要调 osSemaphoreRelease。
  *            本工程在 hcsr04.c 里设成 6。
  */
void TIM3_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim3);
}

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
