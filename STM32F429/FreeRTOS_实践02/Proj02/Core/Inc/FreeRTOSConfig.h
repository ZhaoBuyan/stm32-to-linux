/**
 ******************************************************************************
 * @file    FreeRTOSConfig.h
 * @brief   FreeRTOS 内核配置（等价于 STM32CubeMX 生成的内容）
 *
 * 这份文件是"工程结构分析"那题里要你说明的文件之一。
 * 下面每一项都标了它控制什么、为什么是这个值。
 ******************************************************************************
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* ============================ CMSIS 设备头 ============================ */

/* CMSIS-RTOS2 的适配层 freertos_os2.h 里有一句：
 *     #include CMSIS_device_header
 * 它期望这个宏展开成 "stm32f4xx.h"（**带引号**）。
 *
 * 有些教程会让你把 CMSIS_device_header="stm32f4xx.h" 写进 Keil 的 Define 框，
 * 但 Keil 解析 Define 时会把引号吃掉，展开成裸的 stm32f4xx.h ->
 * 报 "error: #13: expected a file name"。
 *
 * 所以这里直接在头文件里定义，最稳。 */
#ifndef CMSIS_device_header
#define CMSIS_device_header "stm32f4xx.h"
#endif

/* ============================ 基础 ============================ */

/* 抢占式调度：高优先级任务就绪就立刻抢 CPU。实验 02/04 的现象全靠它 */
#define configUSE_PREEMPTION                    1

/* 同优先级任务按时间片轮流跑（各一个 tick）。实验 02 两个任务同优先级时靠它 */
#define configUSE_TIME_SLICING                  1

/* 优化任务选择：用 CLZ 指令 + 就绪优先级位图，比通用链表快。
 * 但它要求 configMAX_PRIORITIES <= 32，而 CMSIS 要求 56，
 * 所以这里**必须关掉**，改用通用的双向链表查就绪任务。
 * （代价是每次切换多几次内存访问，对两个任务的作业无影响） */
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0

/* 空闲任务让出 CPU 时钩子（本次不用） */
#define configUSE_IDLE_HOOK                     0

/* tick 钩子（本次不用） */
#define configUSE_TICK_HOOK                     0

/* 内核时钟 = 180MHz。写错的话 osDelay(500) 就不是 500ms 了。
 *
 * ⚠️ 这里用**字面量**而不是 SystemCoreClock：
 *    port.c 只 include 了 FreeRTOS.h 和 task.h，拿不到 CMSIS 的设备头，
 *    写 SystemCoreClock 会报 "identifier SystemCoreClock is undefined"。
 *    FreeRTOS 官方文档也建议这么写。 */
#define configCPU_CLOCK_HZ                      ( 180000000UL )

/* SysTick 的时钟源 = HCLK = 180MHz（CTRL 的 CLKSOURCE 位选内核时钟） */
#define configSYSTICK_CLOCK_HZ                  ( 180000000UL )

/* 每秒多少个 tick。1000 → 1 tick = 1ms → osDelay 的参数可以当毫秒用 */
#define configTICK_RATE_HZ                      ( ( TickType_t ) 1000 )

/* 优先级档数。**CMSIS-RTOS2 适配层要求必须正好是 56**
 * （osPriority 有 56 个等级，适配层要做一对一映射，见 freertos_os2.h）。 */
#define configMAX_PRIORITIES                    ( 56 )

/* 最小任务栈（单位：字，1 字 = 4 字节）。128 字 = 512 字节 */
#define configMINIMAL_STACK_SIZE                ( ( uint16_t ) 128 )

/* 空闲任务的栈。有软件定时器时要更大些 */
#define configTIMER_TASK_STACK_DEPTH            ( 256 )

/* 内核对象用 heap_4 动态分配。15360 字节 = 15KB，两个任务足够 */
#define configTOTAL_HEAP_SIZE                   ( ( size_t ) ( 16 * 1024 ) )

/* 任务名长度上限（调试用） */
#define configMAX_TASK_NAME_LEN                 ( 16 )

/* tick 类型 32 位 */
#define configUSE_16_BIT_TICKS                  0

/* 调度器挂起时也让 tick 继续走（HAL_Delay 依赖 HAL 的 tick，不依赖这个） */
#define configUSE_TICKLESS_IDLE                 0

/* ============================ 同步机制 ============================ */

#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1

/* 队列登记表大小（调试器里能看到队列名字） */
#define configQUEUE_REGISTRY_SIZE               8

/* 软件定时器：CMSIS-RTOS2 的 osTimerNew 需要它 */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                10

/* ============================ 内存 ============================ */

/* 必须与 heap_4.c 一致：分配的字节数小于这个值时从堆里切，
 * 大了就返回 NULL（不会崩，但要检查） */
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ============================ 钩子与检查 ============================ */

/* 栈溢出检查：方法 2 = 栈尾魔数 + 越界双重检查。开发期一定要开 */
#define configCHECK_FOR_STACK_OVERFLOW          2

/* 堆分配失败钩子（写进 freertos.c） */
#define configUSE_MALLOC_FAILED_HOOK            1

/* 运行时统计（显示各任务 CPU 占比，可选） */
#define configGENERATE_RUN_TIME_STATS           0

/* 任务状态查询：uxTaskGetSystemState / vTaskList 需要 */
#define configUSE_TRACE_FACILITY                1

/* ============================ 中断优先级 ============================ */

/* STM32 的优先级寄存器是 8 位，但只实现高 4 位 */
#define configPRIO_BITS                         4

/* 数值 >= 5 的中断才允许调用 xxxFromISR() 版本的 API。
 * 违反不会立刻报错，而是偶发 HardFault —— 这是 FreeRTOS 最隐蔽的坑 */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY  5
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )

/* 内核自己的中断（SysTick/PendSV）用最低优先级 */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY       15
#define configKERNEL_INTERRUPT_PRIORITY \
    ( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )

/* ============================ 断言 ============================ */

/* 断言失败时调用 vAssertCalled(file, line)，实现在 freertos.c。
 *
 * ⚠️ 必须在这里补原型。否则内核的每个 .c 文件用 configASSERT 时都会报
 *    "function vAssertCalled declared implicitly" —— 实测会刷 161 条警告。
 *    （uint32_t 能直接用，因为 FreeRTOS.h 在 include 本文件之前已经包含了
 *     stdint.h） */
void vAssertCalled( const char * pcFile, uint32_t ulLine );

#define configASSERT( x ) if( ( x ) == 0 ) { taskDISABLE_INTERRUPTS(); \
    vAssertCalled( __FILE__, __LINE__ ); }

/* ============================ 中断向量重定向 ============================ */

/* ★ 把内核的三个异常处理函数映射到 startup 向量表里的名字。
 *
 *   startup_stm32f429xx.s 里写的是 SVC_Handler / PendSV_Handler / SysTick_Handler，
 *   而 port.c 里定义的是 vPortSVCHandler / xPortPendSVHandler / xPortSysTickHandler。
 *
 *   ⚠️ 这里**只映射前两个，不能映射 SysTick**！
 *
 *   因为用了 CMSIS-RTOS2（cmsis_os2.c），它自己实现了 SysTick_Handler：
 *
 *       void SysTick_Handler(void) {
 *         SysTick->CTRL;                                  // 清溢出标志
 *         if (xTaskGetSchedulerState() != NOT_STARTED)
 *           xPortSysTickHandler();                        // 再调内核的节拍处理
 *       }
 *
 *   如果这里也把 xPortSysTickHandler 定义成 SysTick_Handler，
 *   port.o 和 cmsis_os2.o 就会各有一个 SysTick_Handler ->
 *   链接报 L6200E: Symbol SysTick_Handler multiply defined。
 *
 *   （这是改用 CMSIS-RTOS2 时和"纯 FreeRTOS"写法最容易踩的差异）
 *
 *   ⚠️ 同时 stm32f4xx_it.c 里也不能再定义 SVC_Handler / PendSV_Handler。 */
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler

/* ============================ 可选 API ============================ */

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 1
#define INCLUDE_xTaskGetHandle                  1
#define INCLUDE_xQueueGetMutexHolder            1
#define INCLUDE_xSemaphoreGetMutexHolder        1

#endif /* FREERTOS_CONFIG_H */
