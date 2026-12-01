# Bug 记录表 · 工程实践01 FreeRTOS

> 提交要求第 2 项。下面每一条都是**这个工程实际编译/链接时真实报出来的错**，
> 附了报错原文、定位过程和修改依据。

---

## 汇总表

| # | 现象（报错原文） | 排查过程 | 原因 | 解决 |
|---|---|---|---|---|
| 1 | `#error: configUSE_PORT_OPTIMISED_TASK_SELECTION can only be set to 1 when configMAX_PRIORITIES is less than or equal to 32` | 一开始把 `configMAX_PRIORITIES` 设成 32 想满足它，结果又报第 2 条 | Cortex-M4F 移植层默认开"优化任务选择"（用 CLZ 指令 + 就绪优先级位图找最高优先级），要求档数 ≤ 32 | 两个约束冲突，只能关掉优化选择：`configUSE_PORT_OPTIMISED_TASK_SELECTION 0` |
| 2 | `#error: "Definition configMAX_PRIORITIES must equal 56 to implement Thread Management API."` | 查 `freertos_os2.h` 第 299 行 | CMSIS-RTOS2 的 `osPriority` 有 56 档（Idle..Realtime7），适配层要做**一对一**映射 | `configMAX_PRIORITIES` 必须 = 56 |
| 3 | `#13: expected a file name`（`freertos_os2.h(31)`）| 打开该行，是 `#include CMSIS_device_header` | 这个宏没定义。有些教程让你写进 Keil 的 `Define` 框，但 **Keil 解析时会吃掉引号**，展开成裸的 `stm32f4xx.h` | 写进 `FreeRTOSConfig.h`：`#define CMSIS_device_header "stm32f4xx.h"` |
| 4 | `#20: identifier "SystemCoreClock" is undefined`（`port.c(712)`）| 看报错行是 `configSYSTICK_CLOCK_HZ / configTICK_RATE_HZ`，而 `configSYSTICK_CLOCK_HZ` 默认等于 `configCPU_CLOCK_HZ` | 我把它写成了 `SystemCoreClock`，但 `port.c` 只 include 了 `FreeRTOS.h` / `task.h`，拿不到 CMSIS 设备头 | 改成字面量 `180000000UL`（FreeRTOS 官方文档也建议这么写）|
| 5 | `L6200E: Symbol SysTick_Handler multiply defined (by port.o and cmsis_os2.o)` | 在 `cmsis_os2.c` 里搜 `SysTick`，发现它自己实现了 `SysTick_Handler`，内部再调 `xPortSysTickHandler()` | `FreeRTOSConfig.h` 里把 `xPortSysTickHandler` 重映射成了 `SysTick_Handler`，于是 `port.o` 和 `cmsis_os2.o` 各有一个同名函数 | **只映射 SVC 和 PendSV，不映射 SysTick** |
| 6 | 161 条 `#223-D: function "vAssertCalled" declared implicitly` | 看警告全来自内核各 .c 文件，都用了 `configASSERT` | `configASSERT` 里调 `vAssertCalled`，但没给原型（定义在 `freertos.c` 里，内核编译时看不到）| 在 `FreeRTOSConfig.h` 里补 `void vAssertCalled(const char*, uint32_t);` |
| 7 | `#error: "include FreeRTOS.h must appear in source files before include task.h"` | 报在 `freertos.c`，但那个文件明明是 FreeRTOS.h 在前 | 我给 `MX_FREERTOS_Init` 建了个 `Core/Inc/freertos.h`。**Windows 文件名不区分大小写**，`#include "FreeRTOS.h"` 被解析到了我这个 20 行的头文件上 | 删掉 `freertos.h`，原型直接写在 `main.c` 里（CubeMX 本来也不生成这个头文件）|
| 8 | 时基中断优先级是 0 | 看 `stm32f4xx_hal_msp.c` 里 CubeMX 生成的 `HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 0, 0)` | CubeMX 按裸机工程的习惯给了最高优先级；FreeRTOS 要求会碰内核状态的中断优先级数值 ≥ 5 | 改成 15（最低） |

---

## 调试方法总结

### 1. 报错里有"#error"的，绝大多数是**配置约束**，不是语法错

第 1、2、3、7 条都是配置层面。**先读报错里的英文原句**，它通常直接告诉你要改哪个宏。
FreeRTOS 的内核头文件里有很多这种"编译期自检"，是好事 —— 配置错了编不过，比运行起来偶发死机强得多。

### 2. 同一个符号在两处定义，先找"谁偷偷给你加了 #define"

第 5 条很典型：`port.c` 里定义的函数名不是 `SysTick_Handler`，是 `xPortSysTickHandler`。
是 `FreeRTOSConfig.h` 里的 `#define` 把它改了名，才和 `cmsis_os2.c` 撞上。
**遇到 `multiply defined`，先查宏重映射，再查重复文件。**

### 3. 文件名大小写问题在 Windows 上极难发现

第 7 条：报错说"FreeRTOS.h 必须在 task.h 之前 include"，而代码里明明在前。
**看到"顺序明明对却报顺序错"，就要怀疑 include 解析到了别的同名文件。**
Windows 文件系统不区分大小写，Linux 区分 —— 这类工程挪到 Linux 上编译可能又是另一个结果。

### 4. 警告数量突然异常（161 条），说明是同一个根因

不要一条条看。**按警告编号分组统计**，发现 161 条全是 `#223-D`、全是同一个函数，
补一个原型就全消了。

### 5. 移植层的官方文档比博客可靠

第 4 条如果去翻 FreeRTOS 官方文档的 `configCPU_CLOCK_HZ` 说明，
会发现它明确建议用字面量而不是 `SystemClock`。

---

## 怎么用这张表

答辩被问"遇到过什么问题"时，**讲第 5 条和第 7 条** —— 这两个最能体现你真读了代码：

- 第 5 条说明你搞清了 CMSIS-RTOS2 和裸 FreeRTOS 的差异
- 第 7 条说明你会从"报错内容和代码对不上"反推真实原因
