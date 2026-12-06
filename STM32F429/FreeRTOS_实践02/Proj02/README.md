# 基于 FreeRTOS 的实时距离监测与报警终端

> 平台：野火 STM32F429 挑战者 V2（STM32F429IGT6，25 MHz 晶振）
> 工具：Keil MDK5 · STM32CubeF4 HAL V1.28.3 · FreeRTOS（CMSIS-RTOS2 接口）
> 状态：**编译 0 Error 0 Warning**，Code 21,656 B

---

## 一、接线表

### 超声波 HC-SR04（5V 供电）

| 模块引脚 | 接到 | 说明 |
|---|---|---|
| VCC | **5V** | 模块必须 5V |
| GND | GND | 共地 |
| TRIG | **PB0** | GPIO 输出，发 10µs 高脉冲 |
| ECHO | **PB1** | TIM3_CH4 输入捕获，测回波宽度 |

> ⚠️ ECHO 是 5V 输出。PB1 是 5V 容忍（FT）引脚，可直接接。
> 不放心的话串 1k + 2k 分压。

### 有源蜂鸣器（3 线模块）

| 模块引脚 | 接到 |
|---|---|
| VCC | 3.3V 或 5V（看模块）|
| GND | GND |
| IO | **PB2**（高电平响）|

> 用外接模块而不是板载蜂鸣器：板载的在原理图上由三极管驱动，
> MCU 侧网络标号无法从 PDF 可靠提取，猜错就完全不响。
> 如果确认了板载引脚，改 `Core/Inc/bsp_pins.h` 里的 `BEEP_PORT/BEEP_PIN` 即可。

### OLED 0.96" SSD1306（I2C）

| 模块引脚 | 接到 |
|---|---|
| SCL | **PB6**（I2C1_SCL）|
| SDA | **PB7**（I2C1_SDA）|
| VCC / GND | 3.3V / GND |

### 板载资源

| 功能 | 引脚 | 说明 |
|---|---|---|
| LED 红 | PH10 | 共阳极，**低电平亮** |
| LED 绿 | PH11 | 同上 |
| LED 蓝 | PH12 | 同上，**心跳灯** |
| KEY1 | PA0 | 内部下拉，按下为高 —— 开关声音报警 |
| 串口 | PA9 / PA10 | USART1，115200-8-N-1 |

---

## 二、任务划分

| 任务 | 优先级 | 周期 | 栈 | 职责 |
|---|---|---|---|---|
| `MeasureTask` | AboveNormal (32) | 200 ms | 256 字 | 触发测距、**阻塞等信号量**、算距离、发布结果 |
| `ApplicationTask` | Normal (24) | 100 ms | 512 字 | OLED 显示、RGB 报警、蜂鸣器节奏、按键、串口 |
| `HeartbeatTask` | Low (8) | 100 ms | 128 字 | 翻转蓝灯，证明调度器还活着 |

### 为什么这样分

- **MeasureTask 优先级最高**：它每 200ms 只有很短的工作，等回波时**阻塞**不占 CPU。
  给高优先级是为了它被信号量唤醒后立刻算出结果，不被显示/串口拖延。
- **ApplicationTask 独立**：刷一屏 OLED 要几毫秒到几十毫秒（I2C），
  和测距放同一个任务会把 200ms 周期拖歪。
- **HeartbeatTask 最低**：只是"系统还活着"的指示。反过来它还能当诊断工具 ——
  **故障时如果心跳还在闪，说明调度器没死，只是测距失败**。

---

## 三、同步设计（本题的核心）

```
        ┌──────────────────┐
        │  TIM3 捕获中断    │  上升沿记起始、下降沿算脉宽
        │  （ISR，尽量短）  │
        └────────┬─────────┘
                 │ osSemaphoreRelease()    ← 在中断里释放
                 ▼
        ┌──────────────────┐
        │   二值信号量      │  初始不可用（osSemaphoreNew(1, 0, NULL)）
        └────────┬─────────┘
                 │ osSemaphoreAcquire(40ms)  ← 拿不到就阻塞
                 ▼
        ┌──────────────────┐
        │   MeasureTask     │  算出距离，写共享结构体
        └────────┬─────────┘
                 │ 写（加互斥量）
                 ▼
        ┌──────────────────┐
        │   g_dist          │  距离 / 等级 / 有效标志 / 计数
        └────────┬─────────┘
                 │ 读（加互斥量）
                 ▼
        ┌──────────────────┐
        │ ApplicationTask   │  OLED / 报警 / 串口
        └──────────────────┘
```

### 为什么不用全局标志位轮询

题目明确禁止。技术上区别在于：

| | 全局标志位轮询 | 二值信号量 |
|---|---|---|
| 等的时候 | `while(flag==0);` **占着 CPU** | 任务进入**阻塞态**，CPU 让给别人 |
| 响应延迟 | 取决于轮询间隔 | 中断释放后**立刻**唤醒（PendSV 切换）|
| 其他任务 | 被拖慢甚至饿死 | 正常运行 |

### 为什么共享变量要加互斥量

`g_dist` 有 6 个字段，32 位 MCU 一次只能原子读写 4 字节。
如果 ApplicationTask 正在读 `distance_cm` 时被打断、MeasureTask 写入了新的
`distance_cm` 但还没写 `level`，就会读到"新距离 + 旧等级"这种半新半旧的数据。

### 蜂鸣器节奏：不用忙等待

题目要求"间歇报警不得通过长时间忙等待实现"。本工程用**时间戳取模**：

```c
phase = now % (on_ms + off_ms);
if (phase < on_ms) BEEP_ON(); else BEEP_OFF();
```

每次进 ApplicationTask 算一下该响还是该停，然后立刻 `osDelay(100)` 让出 CPU。
全程没有 `while` 空转。

| 等级 | 响/停 |
|---|---|
| FAR（>50cm）| 不响 |
| MID（20~50cm）| 响 100ms / 停 400ms |
| NEAR（≤20cm）| 响 100ms / 停 100ms |
| FAULT（超时/无效）| 响 100ms / 停 900ms |

---

## 四、超时与异常处理（F07）

MeasureTask 拿信号量只等 **40ms**（`ECHO_TIMEOUT_MS`）：

```c
Hcsr04_ResetCapture();                  /* ① 清残留 */
Hcsr04_Trigger();                       /* ② 发触发脉冲 */
st = osSemaphoreAcquire(g_echo_done, ECHO_TIMEOUT_MS);   /* ③ 阻塞等 */
if (st != osOK) App_PublishTimeout();   /* ④ 超时 -> 标记无效 */
osDelayUntil(next_tick);                /* ⑤ 固定 200ms 周期，进下一轮 */
```

**超时后必须做的三件事**：

1. **不清残留会出问题** —— 上一次迟到的中断可能在下一轮刚触发时就释放了信号量，
   让任务拿到一个"上次的回波"，测出完全错误但看起来正常的值。
   `Hcsr04_ResetCapture()` 会把捕获极性复位、把信号量排空。
2. **不能死等** —— 死等会让显示、按键、心跳全部停掉，违背 F07。
3. **不影响其他任务** —— 超时只是标记 `valid=0`，下个周期照常再试；
   传感器插回来就自动恢复。

另外脉宽超出 100~25000µs 也按无效处理（没接传感器时 ECHO 会浮空）。

---

## 五、编译与运行

```
1. Keil 打开 MDK-ARM\Proj02.uvprojx
2. F7 编译（应 0 Error 0 Warning）
3. ST-LINK 接 SWD，F8 下载
4. 串口助手：115200 8-N-1
5. 复位
```

### 预期现象

| 观察点 | 现象 |
|---|---|
| 蓝灯 PH12 | 每 100ms 翻转（心跳）|
| OLED | `DIST: xx cm` / `LV: FAR` / `BEEP: ON` / `OK: n` / `TO: n` |
| 串口 | 每 500ms 一行 `[DIST] 35 cm pulse=2030 us level=MID beep=ON ok=12 to=0` |
| 手掌靠近 >50cm | 绿灯，不响 |
| 靠近到 20~50cm | 黄灯（红+绿），蜂鸣器响 100ms 停 400ms |
| 靠近到 <20cm | 红灯，蜂鸣器响 100ms 停 100ms |
| 按 KEY1 | 蜂鸣器静音/恢复，OLED 上 `BEEP` 跟着变 |
| 拔掉 ECHO 线 | 红灯闪 + `level=FAULT` + `to` 计数上涨，**蓝灯仍在闪** |

### 故障注入测试（对应 F07）

| 操作 | 预期 |
|---|---|
| 拔掉 ECHO 线 | 超时进入 FAULT，显示/按键/心跳**继续正常** |
| 拔掉超声波 VCC | 同上 |
| 手挡住传感器贴到很近 | 读数变小，等级切 NEAR |
| 传感器前放软布（吸声）| 收不到回波 → 超时 → FAULT，拿开自动恢复 |
| 按 KEY1 静音 | 蜂鸣器停，但指示灯和显示照常更新 |

---

## 六、目录结构

```
Proj02/
├── Core/
│   ├── Inc/
│   │   ├── bsp_pins.h              ★ 全部引脚 + 阈值，改接线只改这里
│   │   ├── app_shared.h            共享数据结构 + 同步对象声明
│   │   ├── hcsr04.h                超声波驱动接口
│   │   ├── oled.h                  SSD1306 驱动
│   │   ├── FreeRTOSConfig.h        内核配置
│   │   └── main.h
│   └── Src/
│       ├── main.c                  初始化流程
│       ├── freertos.c              ★ 3 个任务 + 信号量/互斥量 + 报警状态机
│       ├── hcsr04.c                ★ TIM3 双沿输入捕获 + DWT 微秒延时
│       ├── oled.c                  SSD1306（复用 I2C_test 里的驱动）
│       ├── stm32f4xx_it.c          TIM3/TIM6 中断入口
│       ├── stm32f4xx_hal_timebase_tim.c   HAL 时基 = TIM6
│       └── stm32f4xx_hal_msp.c
├── Drivers/                        HAL + CMSIS
├── Middlewares/Third_Party/FreeRTOS/  内核 + CMSIS_RTOS2 + RVDS/ARM_CM4F + heap_4
└── MDK-ARM/Proj02.uvprojx
```

---

## 七、关键配置（写进 `FreeRTOSConfig.h` 并注释了原因）

| 配置 | 值 | 为什么 |
|---|---|---|
| `configTICK_RATE_HZ` | 1000 | 1 tick = 1ms，`osDelay(200)` 就是 200ms |
| `configMAX_PRIORITIES` | 56 | **CMSIS-RTOS2 适配层要求正好 56** |
| `configUSE_PORT_OPTIMISED_TASK_SELECTION` | 0 | 要求 ≤32 档，和上一条冲突，只能关掉 |
| `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY` | 5 | **中断优先级数值 ≥5 才能调 RTOS API** |
| TIM3 NVIC 优先级 | **6** | 满足上一条；填 0~4 会在 ISR 里调 API 时偶发 HardFault |
| TIM6 NVIC 优先级 | 15 | HAL 时基，不调 RTOS API，给最低 |
| `configTOTAL_HEAP_SIZE` | 16 KB | 三个任务 + 互斥量 + 信号量够用 |

---

## 八、已知限制

- **没有上板实测**：这份工程是编译通过的完整代码，引脚和逻辑按野火挑战者 V2 的
  已知资源规划，但 HC-SR04 / 蜂鸣器 / OLED 的实际读数与现象需要你接上硬件验证。
- HC-SR04 量程约 2~400cm，本工程把 100~25000µs 之外的脉宽判为无效。
- 板载蜂鸣器引脚未确认（见第一节说明），当前用外接模块。
- 未做进阶项（EC11 旋转编码器动态改阈值）。
