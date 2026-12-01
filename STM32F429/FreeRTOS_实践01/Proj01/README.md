# 工程实践01 · FreeRTOS 工程构建与基础应用

> 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振，7 寸屏不参与本次功能）
> 工具：Keil MDK5 · STM32CubeF4 HAL V1.28.3 · FreeRTOS（CMSIS-RTOS2 接口）
> 状态：**编译 0 Error 0 Warning**，Code 14,040 B

---

## 一、实现了什么

| 任务 | 周期 | 优先级 | 栈 | 功能 |
|---|---|---|---|---|
| `LED_Task` | 500 ms | Normal | 128 字 | 翻转 PH10（红灯）|
| `UART_Task` | 1000 ms | Normal | 256 字 | 串口打印任务名 + 运行次数 |

串口：USART1，**PA9=TX / PA10=RX**，**115200 8-N-1**（板载 CH340，插 USB 就是 COM 口）

上电后串口应输出：

```
[UART_Task] run = 1, tick = 1002
[UART_Task] run = 2, tick = 2003
[UART_Task] run = 3, tick = 3004
...
```

`tick` 每两条相差约 1000 —— 这就是节拍准确的证据。

---

## 二、目录结构

```
Proj01/
├── Core/
│   ├── Inc/
│   │   ├── FreeRTOSConfig.h           ★ 内核配置（每个关键项都写了为什么）
│   │   ├── main.h                     引脚定义 LED_R/G/B、KEY1/KEY2
│   │   ├── stm32f4xx_hal_conf.h       HAL 模块开关
│   │   └── stm32f4xx_it.h
│   └── Src/
│       ├── main.c                     ★ 初始化 → MX_FREERTOS_Init() → osKernelStart()
│       ├── freertos.c                 ★ MX_FREERTOS_Init() + 两个任务函数
│       ├── stm32f4xx_hal_timebase_tim.c  ★ HAL 时基改成 TIM6（SysTick 让给内核）
│       ├── stm32f4xx_it.c             只剩内核异常 + TIM6（无 SVC/PendSV/SysTick）
│       ├── stm32f4xx_hal_msp.c        MSP 初始化
│       └── system_stm32f4xx.c
├── Drivers/                           HAL + CMSIS
├── Middlewares/Third_Party/FreeRTOS/Source/
│   ├── tasks.c queue.c list.c timers.c event_groups.c stream_buffer.c croutine.c
│   ├── include/                       21 个内核头文件
│   ├── CMSIS_RTOS_V2/cmsis_os2.c      ★ CMSIS-RTOS2 适配层
│   └── portable/
│       ├── RVDS/ARM_CM4F/port.c       ★ 移植层（SVC/PendSV/SysTick 的汇编实现）
│       └── MemMang/heap_4.c           ★ 内存管理
└── MDK-ARM/Proj01.uvprojx             Keil 工程
```

---

## 三、9 个文件各干什么（作业第六节）

| 文件 | 作用 | 工程里的位置 |
|---|---|---|
| `main.c` | 系统初始化 → 创建任务 → 启动调度器 | `Core/Src/main.c` |
| `freertos.c` | 任务定义、创建与任务入口函数 | `Core/Src/freertos.c` |
| `FreeRTOSConfig.h` | 内核配置参数（tick 频率、优先级数、堆大小…）| `Core/Inc/FreeRTOSConfig.h` |
| `FreeRTOS.h` | 内核基本定义，必须最先 include | `Middlewares/.../include/` |
| `task.h` | 任务管理 API 声明 | 同上 |
| `tasks.c` | 任务管理与调度核心实现 | `Middlewares/.../Source/` |
| `port.c` | 与处理器架构相关的移植代码 | `portable/RVDS/ARM_CM4F/` |
| `heap_4.c` | 内存分配机制（首次适配 + 相邻块合并，能防碎片）| `portable/MemMang/` |
| `cmsis_os2.c` | CMSIS-RTOS2 → FreeRTOS 的适配层 | `CMSIS_RTOS_V2/` |

---

## 四、启动流程

```
main()
  ├─ HAL_Init()                     复位外设；HAL_InitTick() 把时基装到 TIM6
  ├─ SystemClock_Config()           HSE 25MHz → PLL(M=15,N=216,P=2,Q=4) → 180MHz
  ├─ MX_GPIO_Init()                 PH10/11/12 推挽输出，初始高（共阳，灭）
  ├─ MX_USART1_UART_Init()          115200 8N1
  ├─ MX_FREERTOS_Init()             ★ 任务在这里创建（只是登记，还没运行）
  │     ├─ osThreadNew(StartLedTask,  …)
  │     └─ osThreadNew(StartUartTask, …)
  └─ osKernelStart()                ★ 启动调度器，**此后不返回**
        └─ 就绪队列里最高优先级任务开始跑
```

**`osKernelStart()` 之后 main 里再写代码也不会执行** —— 这是思考题 3 的答案。

---

## 五、与裸机工程的三个关键差异

### ① SysTick 归内核，HAL 时基必须换成 TIM6

裸机版 `stm32f4xx_it.c` 里有 `SysTick_Handler` 给 HAL 递增 `uwTick`。
用了 FreeRTOS 之后 SysTick 要拿去做 1ms 节拍，两边抢同一个中断。

所以本工程新增 `stm32f4xx_hal_timebase_tim.c`，把 HAL 时基挪到 TIM6。
**这也是"实验 03 用 HAL_Delay"能正常跑的前提** —— 否则板子会直接卡死。

### ② `stm32f4xx_it.c` 里没有 `SVC_Handler` / `PendSV_Handler`

这两个异常由 `port.c` 接管（`vPortSVCHandler` / `xPortPendSVHandler`），
通过 `FreeRTOSConfig.h` 的两行 `#define` 映射到 startup 向量表里的名字。

### ③ `SysTick_Handler` 由 `cmsis_os2.c` 提供，**不能重映射**

用 CMSIS-RTOS2 时，`cmsis_os2.c` 自己实现了 `SysTick_Handler`，内部再调
`xPortSysTickHandler()`。如果 `FreeRTOSConfig.h` 里也把
`xPortSysTickHandler` 映射成 `SysTick_Handler`，`port.o` 和 `cmsis_os2.o`
会各有一个同名符号 → 链接报 `L6200E: Symbol SysTick_Handler multiply defined`。

**所以只映射 SVC 和 PendSV，SysTick 不要映射。**

---

## 六、4 个修改实验

改 `Core/Src/freertos.c` 里对应的行，然后重新编译下载观察。

| # | 改什么 | 该看什么 |
|---|---|---|
| 01 | `StartLedTask` 里 `osDelay(500)` → `osDelay(2000)` | 串口输出是否受影响 |
| 02 | `LED_Task_attributes.priority` 和 `UART_Task_attributes.priority` 互换 | 两个任务是否都还正常 |
| 03 | `StartLedTask` 里 `osDelay(500)` → `HAL_Delay(500)` | 串口节奏是否变乱 |
| 04 | LED 优先级改成 `osPriorityRealtime`，**删掉** `osDelay` | 串口是否彻底停 |

预期现象的详细分析见 [`../指导.md`](../指导.md) 第四节。
**实测结果以你自己看到为准，写进 Bug 记录表。**

> 实验 04 完成后记得把 `osDelay` 加回去、优先级改回 Normal。

---

## 七、编译与下载

```
1. Keil 打开 MDK-ARM\Proj01.uvprojx
2. F7 编译（应显示 0 Error 0 Warning）
3. ST-LINK 接 SWD，F8 下载
4. 串口助手：COM 口，115200 8-N-1，打开串口
5. 按下板子 RESET
```

预期：红灯每 500ms 亮灭一次；串口每 1000ms 出一行 `[UART_Task] run = N`。

输出文件：`MDK-ARM/Game/Proj01.hex`（42,020 B）

---

## 八、踩过的坑（可直接进 Bug 记录表）

| # | 现象 | 原因 | 解决 |
|---|---|---|---|
| 1 | `#error: configUSE_PORT_OPTIMISED_TASK_SELECTION can only be set to 1 when configMAX_PRIORITIES is less than or equal to 32` | Cortex-M4F 移植层默认开"优化任务选择"（CLZ 位图），要求优先级档数 ≤ 32 | 但 CMSIS-RTOS2 又要求必须 = 56，所以只能把这个特性**关掉**（`configUSE_PORT_OPTIMISED_TASK_SELECTION 0`）|
| 2 | `#error: "Definition configMAX_PRIORITIES must equal 56"` | CMSIS-RTOS2 的 `osPriority` 有 56 档，适配层要做一对一映射 | 设成 56 |
| 3 | `#13: expected a file name`（`freertos_os2.h:31`）| 该文件有 `#include CMSIS_device_header`，这个宏没定义 | 在 `FreeRTOSConfig.h` 里 `#define CMSIS_device_header "stm32f4xx.h"`。**写进 Keil 的 Define 框不行**，Keil 会把引号吃掉 |
| 4 | `identifier "SystemCoreClock" is undefined`（`port.c:712`）| `configCPU_CLOCK_HZ` 用了 `SystemCoreClock`，但 `port.c` 只 include 了 `FreeRTOS.h`/`task.h`，拿不到 CMSIS 设备头 | 改成字面量 `180000000UL` |
| 5 | `L6200E: Symbol SysTick_Handler multiply defined` | 既有 `FreeRTOSConfig.h` 的重映射，又有 `cmsis_os2.c` 自己的实现 | 去掉 `xPortSysTickHandler` 的重映射（见第五节③）|
| 6 | 161 条 `function "vAssertCalled" declared implicitly` | `configASSERT` 里调了它，但没有原型 | 在 `FreeRTOSConfig.h` 里补 `void vAssertCalled(const char*, uint32_t);` |
| 7 | `#error: "include FreeRTOS.h must appear in source files before include task.h"` | 我给 `MX_FREERTOS_Init` 建了个 `Core/Inc/freertos.h`，**Windows 文件名不区分大小写**，它把内核的 `FreeRTOS.h` 顶掉了 | 删掉那个头文件，原型直接写在 `main.c` 里 |

---

## 九、学习思考题

8 个问题的答案见 [`../指导.md`](../指导.md) 第五节。

---

## 十、注意

本工程的 `Core/` 与 `Middlewares/` 是按 **STM32CubeMX 生成的目录结构与代码风格**组织的，
FreeRTOS 内核与 CMSIS-RTOS2 适配层直接取自 STM32CubeF4 V1.28.3 官方包。

**没有附带 `.ioc` 文件** —— 因为 `.ioc` 由 CubeMX 的图形界面生成，
手写的 `.ioc` 打开后大概率会被 CubeMX 判定为不完整。
如果课程要求提交 `.ioc`，请按 [`../指导.md`](../指导.md) 第二节在 CubeMX 里点一遍再 Generate，
生成的代码结构与本工程一一对应（配置项、引脚、时钟参数都写在指导里）。
