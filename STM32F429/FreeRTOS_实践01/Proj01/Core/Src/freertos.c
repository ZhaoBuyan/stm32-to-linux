/**
 ******************************************************************************
 * @file    freertos.c
 * @brief   FreeRTOS 应用层：任务创建与任务函数（CubeMX 生成的同名文件）
 *
 * 这个文件是"工程结构分析"那题的核心：
 *   任务在哪里创建 —— MX_FREERTOS_Init()
 *   任务函数体在哪 —— StartLedTask() / StartUartTask()
 *
 * ============================ 两个任务 ============================
 *
 *   LED_Task    500ms  翻转 PH10（红灯）      优先级 Normal   栈 128 字
 *   UART_Task   1000ms 串口打印运行次数        优先级 Normal   栈 256 字
 *
 * 栈为什么 UART 要 256：里面要跑 snprintf，局部数组会占栈。
 ******************************************************************************
 */
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

#include <stdio.h>

/* huart1 定义在 main.c 里 */
extern UART_HandleTypeDef huart1;

/* ---------------- 任务句柄（CubeMX 会生成这些全局变量）---------------- */
osThreadId_t LED_TaskHandle;
const osThreadAttr_t LED_Task_attributes = {
  .name       = "LED_Task",
  .stack_size = 128 * 4,          /* 注意：CMSIS 这边单位是**字节**，所以乘 4 */
  .priority   = (osPriority_t) osPriorityNormal,
};

osThreadId_t UART_TaskHandle;
const osThreadAttr_t UART_Task_attributes = {
  .name       = "UART_Task",
  .stack_size = 256 * 4,
  .priority   = (osPriority_t) osPriorityNormal,
};

/* ============================================================================
 * 任务函数声明
 * ========================================================================== */
void StartLedTask(void *argument);
void StartUartTask(void *argument);

/* ============================================================================
 * MX_FREERTOS_Init —— ★ 任务在这里被创建
 *
 * 注意：这里只是"登记"，任务还不会运行。
 * 真正开始跑是在 main() 里调用 osKernelStart() 之后。
 * ========================================================================== */
void MX_FREERTOS_Init(void)
{
  /* 创建 LED 任务 */
  LED_TaskHandle = osThreadNew(StartLedTask, NULL, &LED_Task_attributes);

  /* 创建 UART 任务 */
  UART_TaskHandle = osThreadNew(StartUartTask, NULL, &UART_Task_attributes);
}

/* ============================================================================
 * LED 任务：每 500ms 翻转一次红灯
 * ========================================================================== */
void StartLedTask(void *argument)
{
  (void)argument;

  for (;;)
  {
    /* 板上 RGB LED 是共阳极接法：引脚拉低 = 灯亮 */
    HAL_GPIO_TogglePin(GPIOH, GPIO_PIN_10);

    /* ★ RTOS 延时：把任务挂起，CPU 立刻让给别人。
     *   单位是 tick，configTICK_RATE_HZ = 1000，所以 500 tick = 500ms */
    osDelay(500);
  }
}

/* ============================================================================
 * UART 任务：每 1000ms 打印任务名和运行次数
 * ========================================================================== */
void StartUartTask(void *argument)
{
  uint32_t count = 0;
  char     buf[80];

  (void)argument;

  for (;;)
  {
    int n;

    count++;

    /* 不用 printf：CubeMX 生成的工程默认没做 printf 重定向，
     * 直接调 printf 会卡在 __io_putchar 或半主机异常里。
     * 用 snprintf + HAL_UART_Transmit 最稳。 */
    n = snprintf(buf, sizeof(buf),
                 "[UART_Task] run = %lu, tick = %lu\r\n",
                 (unsigned long)count,
                 (unsigned long)osKernelGetTickCount());

    if (n > 0)
    {
      HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)n, 100);
    }

    osDelay(1000);
  }
}

/* ============================================================================
 * 内核钩子（CubeMX 会在 freertos.c 里生成这两个）
 * ========================================================================== */

/* configASSERT 失败时被调用：停在这里，调试器能看到文件和行号 */
void vAssertCalled(const char *pcFile, uint32_t ulLine)
{
  (void)pcFile;
  (void)ulLine;

  taskDISABLE_INTERRUPTS();
  for (;;) { }
}

/* 栈溢出钩子（configCHECK_FOR_STACK_OVERFLOW = 2） */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
  (void)xTask;
  (void)pcTaskName;

  taskDISABLE_INTERRUPTS();
  for (;;) { }
}

/* 堆分配失败钩子 */
void vApplicationMallocFailedHook(void)
{
  taskDISABLE_INTERRUPTS();
  for (;;) { }
}

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
