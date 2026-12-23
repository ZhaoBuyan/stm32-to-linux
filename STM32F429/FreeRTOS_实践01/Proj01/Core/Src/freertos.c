/**
 ******************************************************************************
 * @file    freertos.c
 * @brief   FreeRTOS 应用层：任务创建与任务函数（CubeMX 生成的同名文件）
 *
 * ============================ 两个任务 ============================
 *
 *   LED_Task    500ms  翻转 PH10（红灯）    优先级 Normal       栈 128 字
 *   UART_Task   1000ms 串口打印运行次数      优先级 BelowNormal  栈 256 字
 *
 * 为什么两个优先级给的不一样：
 *   实验 02 要求"交换两个任务的优先级"。如果两个都是 Normal，交换了等于没换，
 *   看不出任何区别。所以这里刻意给成一高一低，交换才有意义。
 *   （两者都被 osDelay 阻塞，所以平时看不出差异 —— 这正是实验 02 的结论。）
 *
 * ============================ 实验开关 ============================
 *
 * 只改下面 EXPERIMENT 这一个数字，重新编译下载，就能做题目要求的 4 个实验。
 *
 *   0 = 正常程序（提交用这个）
 *   1 = LED 延时 500 -> 2000ms        观察串口是否受影响
 *   2 = 交换两个任务的优先级           观察是否都还正常
 *   3 = LED 的 osDelay 换成 HAL_Delay  观察串口节奏
 *   4 = LED 最高优先级 + 去掉延时       观察串口是否停止
 *
 * ⚠️ 做完实验记得改回 0。
 ******************************************************************************
 */
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

#include <stdio.h>

/* ★ 实验开关 */
#define EXPERIMENT      0

/* huart1 定义在 main.c 里 */
extern UART_HandleTypeDef huart1;

/* ============================================================================
 * 任务优先级（实验 02 会交换这两个）
 * ========================================================================== */

/* 正常程序：LED 比 UART 高一点点，但两者都会 osDelay 阻塞，所以看不出差别 */
#define PRIO_LED_NORMAL     osPriorityNormal        /* 24 */
#define PRIO_UART_NORMAL    osPriorityBelowNormal   /* 16 */

#if (EXPERIMENT == 2)
  /* 实验 02：交换 */
  #define PRIO_LED     PRIO_UART_NORMAL
  #define PRIO_UART    PRIO_LED_NORMAL
#elif (EXPERIMENT == 4)
  /* 实验 04：LED 拉到很高，目的是压死低优先级任务 */
  #define PRIO_LED     osPriorityRealtime         /* 48 */
  #define PRIO_UART    PRIO_UART_NORMAL
#else
  #define PRIO_LED     PRIO_LED_NORMAL
  #define PRIO_UART    PRIO_UART_NORMAL
#endif

/* ============================================================================
 * 任务句柄与属性（CubeMX 会生成这些全局变量）
 * ========================================================================== */
osThreadId_t LED_TaskHandle;
const osThreadAttr_t LED_Task_attributes = {
  .name       = "LED_Task",
  .stack_size = 128 * 4,          /* CMSIS 这边单位是**字节**，所以乘 4 */
  .priority   = (osPriority_t) PRIO_LED,
};

osThreadId_t UART_TaskHandle;
const osThreadAttr_t UART_Task_attributes = {
  .name       = "UART_Task",
  .stack_size = 256 * 4,
  .priority   = (osPriority_t) PRIO_UART,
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
    /* ★ 必须先让内核进入 Ready 状态。CMSIS-RTOS2 的 osKernelStart() 会检查
     *   KernelState == osKernelReady，不调这一句它直接返回 osError、
     *   **不会启动调度器**，随后 main() 走进 Error_Handler 死循环。 */
    (void)osKernelInitialize();

  LED_TaskHandle  = osThreadNew(StartLedTask,  NULL, &LED_Task_attributes);
  UART_TaskHandle = osThreadNew(StartUartTask, NULL, &UART_Task_attributes);
}

/* ============================================================================
 * LED 任务
 * ========================================================================== */
void StartLedTask(void *argument)
{
  (void)argument;

  for (;;)
  {
    /* 板上 RGB LED 是共阳极接法：引脚拉低 = 灯亮 */
    HAL_GPIO_TogglePin(GPIOH, GPIO_PIN_10);

#if (EXPERIMENT == 1)
    /* 实验 01：延时改成 2000ms。串口应该完全不受影响 */
    osDelay(2000);

#elif (EXPERIMENT == 3)
    /* 实验 03：换成 HAL_Delay。
     * HAL_Delay 是**忙等**（死循环查 uwTick），不会把 CPU 让出去。
     * 如果本任务优先级 >= UART 任务，UART 在这一段时间里拿不到 CPU。 */
    HAL_Delay(500);

#elif (EXPERIMENT == 4)
    /* 实验 04：不延时。高优先级任务永远就绪 -> 低优先级任务被饿死。
     * 串口应该彻底没有输出。
     * 注意这里连 Toggle 都去掉，纯死循环，效果更明显。 */
    /* 空转，什么都不做 */

#else
    /* 正常：500ms */
    osDelay(500);
#endif
  }
}

/* ============================================================================
 * UART 任务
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
