# 系统架构（V1.0）

## 1. 分层

```
┌──────────────────────────────────────────────────────────────┐
│ Application  App/app_controller.c                            │
│   trip lifecycle · GNSS service · sensor scheduling · PC cmd  │
│   App/trip_fsm.c · trip_stats.c · crash_detect.c              │
├──────────────────────────────────────────────────────────────┤
│ Services                                                     │
│   protocol · scheduler · event_queue · ringbuf · util_crc     │
│   config_store · trip_store · event_store · ui/gfx/ui         │
├──────────────────────────────────────────────────────────────┤
│ Device Drivers (hardware independent, injected platform_t)    │
│   nmea · mpu6050 · dht11 · ec11 · light · w25qxx              │
├──────────────────────────────────────────────────────────────┤
│ BSP / Platform                                               │
│   bsp_board.h · bsp_sdram.c · bsp_lcd.c · Core/Src/app_port.c │
│   HAL: RCC GPIO DMA USART I2C SPI ADC RTC FMC LTDC            │
└──────────────────────────────────────────────────────────────┘
```

依赖方向严格向下：`App → Services → Drivers → platform_t`。驱动不包含 `stm32f4xx_hal.h`，
因此同一份代码可以在 PC 上编译并跑端到端测试（`Tests/fakes/fake_platform.c`）。

## 2. 主要模块职责

| 模块 | 职责 | 关键约束 |
| --- | --- | --- |
| `nmea.c` | 字节流组句、XOR 校验、RMC 字段解析、UTC | 无浮点、无 `sscanf`；最大 96 B；溢出丢弃整句 |
| `protocol.c` | PC 帧状态机、CRC16、超时复位、编码 | 载荷 ≤64 B；错误后从下一个 SOF 重新同步 |
| `trip_stats.c` | 里程、活动时间、均速/最高速、配速、跳点过滤 | 只在有效点间累计；暂停不跨段 |
| `trip_fsm.c` | 主状态迁移表 | 表驱动；GPS 事件不改变业务状态 |
| `trip_store.c` | 行程槽、点追加、摘要、检索、恢复扫描 | 32 B 记录、按页对齐、逐条 CRC |
| `config_store.c` | 配置 A/B 副本 | 写另一槽 + 回读校验 |
| `event_store.c` | 冲击/故障事件日志 | 4 KiB 扇区 256 条，满后整扇区擦除 |
| `ec11.c` | 正交解码、消抖、短/长按 | 5 ms 轮询；3 ms 边沿消抖；4 步一档 |
| `mpu6050.c` | 量程配置、14 B 突发读、互补滤波 | WHO_AM_I 失败即报故障 |
| `dht11.c` | 单总线位解码、校验、范围检查 | 失败保留旧值但 `valid=false` |
| `light.c` | ADC 8 次平均、百分比/等级 | 不把 ADC 计数标成 lux |
| `ui/` | RGB565 绘制、四页布局、弹窗 | 只依赖帧缓冲，可在 PC 渲染 |
| `app_controller.c` | 组合、命令分发、调度 | 主循环不阻塞；ISR 不解析不写 Flash |

## 3. 运行模型（前后台）

**ISR（短）**

| 中断 | 动作 |
| --- | --- |
| USART2 + DMA1_Stream5（IDLE） | 把 DMA 段压入 GPS 环形缓冲，重启 DMA |
| USART1（RXNE） | 单字节压入 PC 环形缓冲，重新挂接收 |
| SysTick | `HAL_IncTick()` |
| DMA/串口错误 | 重新挂接收，置错误计数 |

**主循环（`main.c`）**

```c
for (;;) {
    board_gps_pump();          // 环形缓冲 → app_feed_gps（组句/解析）
    board_pc_pump();           // 环形缓冲 → app_feed_pc（帧解析/命令）
    app_poll(&app, HAL_GetTick());
    //   proto_poll（帧间超时）
    //   scheduler_run（5/20/100/500/1000 ms 任务）
    //   event_queue 分发（EC11 事件）
    //   LED 心跳 500 ms
}
```

**周期任务**

| 任务 | 周期 | 工作 | 最坏耗时 |
| --- | --- | --- | --- |
| `task_input` | 5 ms | EC11 采样 + 事件入队 | <0.1 ms |
| `task_imu` | 20 ms | MPU 读 14 B、滤波、冲击判定 | I²C 400 kHz 约 0.5 ms |
| `task_env` | 500 ms（DHT 内部 2 s 限速） | DHT11、ADC | DHT 约 25 ms（阻塞，单独任务） |
| `task_ui` | 100 ms | 组模型、整页渲染、present | 800×480 填充约 3–6 ms |
| `task_slow` | 1000 ms | 活动计时、GPS 超时、冲击自动清除 | <0.1 ms |

> DHT11 的 18 ms 起始低电平是该任务内的唯一长阻塞；它不与 GPS/协议共用中断上下文。

## 4. 数据所有权与并发

| 数据 | 生产者 | 消费者 | 保护 |
| --- | --- | --- | --- |
| GPS 字节环 | USART2 DMA ISR | 主循环 | 单生产者/单消费者，head/tail 无锁 |
| PC 字节环 | USART1 ISR | 主循环 | 同上 |
| `app->fix` | 主循环（NMEA 解析） | UI/协议/存储 | 仅主循环写 |
| 事件队列 | 5 ms 任务 | 主循环 | `enter/exit_critical` |
| Flash | 主循环 | 主循环 | 无并发；擦除不在 ISR |

## 5. 错误处理策略

| 故障 | 检测 | 行为 |
| --- | --- | --- |
| GNSS 无数据/无效/超时 | 3 s 无字节 / RMC=V / 超过 `gps_timeout_s` | `gps_state` 降级，UI 显示“未定位/过期”，里程停止累计，主 FSM 不变 |
| MPU 失联 | I²C 返回错误 / WHO_AM_I | `health.mpu_ok=false`，UI 显示“传感器异常”，姿态保留旧值但不刷新 |
| DHT 校验失败 | 校验和/范围 | `valid=false`，显示 `--`，不阻塞其他任务 |
| Flash 写入失败 | 编程/回读 CRC | 记录降级标志、事件日志、UI 提示；继续记录业务，不静默覆盖 |
| 存储满 | 点计数达上限 | 停止写点，UI 显示“存储满”，骑行统计继续 |
| 配置损坏 | 魔数/CRC | 回退另一副本；都坏则恢复默认值 |
| 未知 PC 命令 | 命令分发 | 返回 `RES_BAD_PARAM`，不影响后续帧 |

## 6. 关键设计决策

1. **32 B 轨迹记录**：20 B 记录会跨 256 B 页边界，导致页编程回绕/拆分写入；改为 32 B 后
   8 条/页、128 条/扇区，掉电最多损坏当前记录。
2. **双配置副本 + 序号**：避免擦除中断导致配置全失。
3. **协议载荷上限 64 B**：历史点按 3 点/帧（5+45=50 B）分块，留足余量。
4. **UI 离屏渲染**：把“显示逻辑”与“LTDC 传输”分离，PC 截图即可回归布局与中文字模。
5. **不引入 RTOS/LVGL**：任务周期简单、RAM 充足但时间预算紧；裸机调度更易解释与验收。

## 7. 资源预算

| 资源 | 预算 | 实测（BOARD_LCD_ENABLE=0） |
| --- | --- | --- |
| Flash（代码+常量） | 2 MiB 内部 Flash | 44.8 KiB code + 13.5 KiB RO |
| RAM（.data+.bss） | 256 KiB SRAM | 5.9 KiB ZI + 52 B RW |
| 帧缓冲 | 800×480×2 = 768 000 B | 放 SDRAM（LCD 使能时） |
| 轨迹 RAM 缓冲 | 160 点 × 8 B = 1.28 KiB | 在 `app_t` 内 |
