# 综合上机考核：基于 FreeRTOS 的双通道数据采集与阈值报警系统

> 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
> 工具：Keil MDK5 · STM32CubeF4 HAL V1.28.3 · FreeRTOS（CMSIS-RTOS2）
> 编译：**0 Error 0 Warning**，Code 22,476 B

---

## 一、硬件与固定参数

| 资源 | 用途与参数 |
|---|---|
| 电位器 **PC3**（ADC1_IN13）| 通道 A：原始值 0~4095，阈值 **2048**，每 **200 ms** 采集 |
| **AP3216C**（I2C1，0x1E）| 通道 B：光照原始计数 0~65535，阈值 **1000**，每 **500 ms** 采集 |
| RGB LED：红 PH10 / 绿 PH11 / 蓝 PH12 | 共阳极，**低电平点亮** |
| KEY1：PA0 | 内部下拉，按下为高 —— 按一次禁用/恢复报警 |
| USART1：PA9 TX / PA10 RX | **115200-8-N-1**，每 500 ms 输出一行 |

阈值都是固定常量（`Core/Inc/bsp_pins.h`），没有运行时配置。不需要接其他传感器或显示屏。

---

## 二、任务划分

| 任务 | 优先级 | 周期 | 栈 | 职责 |
|---|---|---|---|---|
| `TaskA` | AboveNormal (32) | 200 ms | 256 字 | 读电位器 → 消息队列（通道 0）|
| `TaskB` | AboveNormal (32) | 500 ms | 384 字 | 读 AP3216C → 消息队列（通道 1）|
| `ProcTask` | Normal (24) | 事件/500 ms | 512 字 | 处理消息、阈值判断、事件组、定时器、串口输出 |
| `TaskKey` | BelowNormal (16) | 10 ms | 128 字 | KEY1 扫描消抖 → 消息队列（通道 0xFF）|

消息结构 `{ 通道号, 数值 }`，通过 `osMessageQueueNew(16, sizeof(Msg_t), NULL)` 创建。

**采集任务**用 `osDelayUntil` 阻塞等待周期；**ProcTask** 用 `osMessageQueueGet(..., 超时到下一个输出时刻)` 阻塞等待，
没有任何忙轮询。

---

## 三、状态机与软件定时器

| 状态 | 条件 | 串口 | RGB |
|---|---|---|---|
| `WAIT` | 任一路还没有有效值 | 无效值输出 `-1` | 灭 |
| `NORMAL` | 两路都未超限 | `NORMAL` | 绿 |
| `WARNING` | 仅 A 或仅 B 超限 | `WARNING` | 黄（红+绿）|
| `PENDING` | 两路同时超限，3 秒计时中 | `PENDING` | 蓝 |
| `ALARM` | 双超限持续满 3 秒 | `ALARM` | 红 |
| `DISABLED` | KEY1 禁用报警 | `DISABLED` | 灭 |

### 事件组

```c
evt_grp = xEventGroupCreate();
EVT_BIT_A = (1u << 0);   /* BIT0：通道 A 超限 */
EVT_BIT_B = (1u << 1);   /* BIT1：通道 B 超限 */
```

每收到一条数据就 `xEventGroupSetBits` / `xEventGroupClearBits` 更新对应位，
状态判断全部基于 `xEventGroupGetBits()` 的实际位值。

### 3 秒单次软件定时器

```c
tmr_alarm = osTimerNew(AlarmTimerCallback, osTimerOnce, NULL, NULL);
osTimerStart(tmr_alarm, pdMS_TO_TICKS(3000));
```

- 双超限 → `PENDING`，启动 3 秒单次定时器
- 计时中仍双超限（重复采样）→ **不重启定时器**
- 计时中任一路恢复 → `osTimerStop` 取消计时
- 到期回调里**复核当前条件**（有效、未禁用、两路仍超限）才进入 `ALARM`
- 报警后任一路恢复 → 退出报警
- 再次双超限 → 重新计满 3 秒
- 计时期间采集与输出照常，没有用长延时代替定时器

### KEY1 禁用/启用

- 按一次 → `DISABLED`，LED 熄灭，取消计时，停止报警
- 再按一次 → 恢复判断；若双超限则**重新计时 3 秒**
- 禁用期间采集、输出、心跳照常

---

## 四、统一输出格式

```
DATA,<毫秒时间戳>,<A值>,<B值>,<状态>
```

示例：

```
DATA,500,-1,-1,WAIT
DATA,1000,2300,800,WARNING
DATA,1500,2300,1200,PENDING
DATA,4500,2400,1300,ALARM
DATA,5000,2400,1300,DISABLED
```

---

## 五、自测步骤（T1~T5）

按下面顺序自测，截图命名与编号一致：

| 编号 | 操作 | 预期 |
|---|---|---|
| **T1** | 两路分别改变输入（转电位器 / 遮光）| 数值变化，500ms 周期输出不中断 |
| **T2** | 均低 → 仅 A 高 → 仅 B 高 | 绿 → 黄 → 黄，状态 NORMAL → WARNING → WARNING |
| **T3** | 两路均超限并保持 | 先蓝（PENDING），约 3 秒后红（ALARM）|
| **T4** | 双超限不足 3 秒即解除，随后再次超限 | 先取消（取消报警），重新计满 3 秒才变红 |
| **T5** | 按 KEY1 禁用，再按恢复 | 熄灯（DISABLED），再按恢复判断；采集始终继续 |

串口观察容差是一个输出周期（不超过 3.5 秒）。

### 自测提示

- 电位器阈值 2048：拧过一半左右就超限
- AP3216C 阈值 1000：用手遮住/手机手电筒照，看数值变化过 1000
- 用串口助手（115200，8N1）记录全部输出为 TXT，即"原始串口日志"

---

## 六、目录

```
综合上机考核/
├── FinalExam.ioc              CubeMX 工程配置
├── Core/
│   ├── Inc/  bsp_pins.h  adc_pot.h  ap3216c.h  FreeRTOSConfig.h  main.h ...
│   └── Src/  main.c  freertos.c  adc_pot.c  ap3216c.c
│             stm32f4xx_it.c  stm32f4xx_hal_msp.c  stm32f4xx_hal_timebase_tim.c
├── Drivers/                   HAL + CMSIS
├── Middlewares/Third_Party/FreeRTOS/   内核 + CMSIS_RTOS2
└── MDK-ARM/FinalExam.uvprojx   Keil 工程（输出 FinalExam/FinalExam.hex）
```

编译：Keil 打开 `MDK-ARM\FinalExam.uvprojx`，F7 → F8 下载。

