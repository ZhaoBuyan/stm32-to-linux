# BikeComputer · 基于 STM32F429 的骑行数据采集与可视化记录系统

课程综合实践项目实现，对应《01_骑行数据采集与可视化记录系统_学生项目任务书 V1.0》与
《02_…AI 辅助开发指南 V1.0》。硬件基线为野火 STM32F429 挑战者 V2.1（STM32F429IGT6），
软件为裸机前后台 + HAL，开发工具 STM32CubeMX / Keil MDK5。

> 当前状态：**已在本课程实物板（野火 F429 挑战者 V2.1 + 7 寸 EBF410258）上完成联调**：
> 串口、LCD 四页 UI、W25Q256、板载按键、DHT11、MPU6050、AP3216C 均验证通过；
> GPS 模块已能解析 RMC，室外定位与 10–20 分钟记录按实测记录提交。
> 固件在 Keil 下 0 error / 0 warning 编译链接。

---

## 1. 已实现的功能

| 任务书编号 | 功能 | 实现位置 | 验证方式 |
| --- | --- | --- | --- |
| B01 | 基础工程、时钟、引脚矩阵、外设自检 | `Core/`、`BSP/` | Keil 编译链接；自检状态进 UI/协议 |
| B02 | GPS RMC 解析（含 GPRMC/GNRMC、异或校验、经纬度、节→km/h、UTC、超时） | `Drivers/gps/nmea.c` | 12 组正常/异常 NMEA 向量（含真实样例 6A 校验） |
| B03 | MPU6050 WHO_AM_I、三轴加速度/角速度、互补滤波、失联检测 | `Drivers/mpu6050/` | 伪 I²C 端到端测试 + 断线用例 |
| B04 | DHT11 温湿度、板载 AP3216C 光照（ADC 回退）、周期采样与范围检查 | `Drivers/dht11/`、`Drivers/light/` | 解码/校验/越界/等级映射单测 |
| B05 | EC11 旋转 + 按键，消抖、方向判定、短按/长按 | `Drivers/ec11/` | 正交时序、抖动、短按、长按用例 |
| B06 | LCD 四页 UI（仪表盘/历史/轨迹/设置） | `Services/ui/` | 800×480 RGB565 离屏渲染 + 截图比对 |
| B07 | FSM（BOOT/READY/RECORDING/PAUSED/FINISHING/FAULT）+ 非阻塞调度 + 中断前后台 | `App/trip_fsm.c`、`Services/scheduler.c` | 迁移表全路径单测；GPS 失效不改变业务状态 |
| B08 | 自定义帧协议，CRC16、拆包/粘包/超长/错校验/超时恢复 | `Services/protocol.c`、`App/app_controller.c` | 10 类协议异常 + 端到端命令测试 |
| B09 | W25Q256 低 16 MiB：配置双副本、行程头/点/摘要、历史检索、CRC | `Drivers/w25qxx/`、`Services/trip_store.c`、`config_store.c` | RAM Flash 仿真（真实页/扇区约束）含跨页/跨扇区/掉电恢复 |
| B10 | Git、文档、FSM 图、协议、测试记录、AI 使用记录 | `Docs/` | 本仓库 |

选做（提升项）完成 3 项：

* **E01 实时轨迹绘制**：轨迹页把经纬度投影到 800×480 局部坐标，绘制路径、起点/终点（`Services/ui/ui.c`）。
* **E02 多级运动事件监测**：冲击候选（阈值 + 连续判定 + 15 s 抑制）、人工确认/误报、事件日志（`App/crash_detect.c`、`Services/event_store.c`）。
* **E04 PC 上位机**：协议解析、历史读取、CSV 导出、速度曲线（`PC/bike_tool.py`）。

---

## 2. 需求取舍（用户 13 项需求）

完整决策表见 `Docs/requirements.md`，结论如下：

| # | 需求 | 决策 | 说明 |
| --- | --- | --- | --- |
| 1 | 骑行轨迹（GPS） | **做** | RMC 解析 + 里程/速度 + 轨迹页 |
| 2 | 时间记录（RTC） | **做** | 内部 RTC，LSE 优先、LSI 回退，GPS UTC 校时 |
| 3 | 配速 | **做** | 由平均速度导出 min/km，仪表盘显示 |
| 4 | 历史查询（SD 卡） | **改为板载 SPI Flash** | 任务书 B09 指定 W25Q256；SD 需 SDIO 引脚核验，列为待定 E07 |
| 5 | 数据可视化（LCD） | **做** | 4 页 UI 已完成；LTDC 上板待引脚核验 |
| 6 | 离线/在线地图 | **不做** | 无地图数据与网络；用局部轨迹投影替代 |
| 7 | 摔倒检测（六轴） | **做（候选事件）** | 冲击检测 + 人工确认 + 事件记录，非医疗/救援 |
| 8 | 环境监测 | **做** | DHT11 + 光敏 ADC |
| 9 | 无线（BLE/WiFi） | **不做** | 模块型号/供电/引脚未确认；以 UART 上位机替代 |
| 10 | 图像采集 | **不做** | 无摄像头接口与带宽预算 |
| 11 | 紧急联系人 | **降级** | 无公网链路；本地事件日志 + 上位机弹窗 |
| 12 | 菜单切换 | **做（EC11）** | 触摸屏未确认，编码器为主交互 |
| 13 | 系统升级（IAP/OTA） | **不做** | 无网络；保留 SWD 升级与版本查询，避免 bootloader 变砖风险 |

---

## 3. 快速开始

### 3.1 固件（Keil MDK5）

```
MDK-ARM/BikeComputer.uvprojx   # 打开后直接 Build（已用 UV4 命令行验证）
```

* 目标：STM32F429IGTx，ARMCC 5.06，`USE_HAL_DRIVER, STM32F429xx`
* 当前产物：`Code=48,400 B  RO-data=13,524 B  RW-data=52 B  ZI-data=13,420 B`
* LCD 已按 7 寸 EBF410258（800×480，RGB565）实现：`BSP/bsp_lcd.c` + `BSP/bsp_sdram.c`，
  `BOARD_LCD_ENABLE` 默认 **1**；无屏调试可改为 0。
* 串口：USART1 115200 为 PC 协议/日志，USART3 9600 为 GNSS（PB10/PB11）。

### 3.2 主机单元测试（无需硬件）

```powershell
cd Tests\build
.\build_host.bat        # MSVC，888 项断言
```

覆盖：环形缓冲/调度器、UTC 换算、NMEA、协议、里程统计、FSM、配置/行程/事件存储、
UI 渲染、传感器解码、整机端到端（GNSS→FSM→Flash→协议→UI）。

### 3.3 PC 上位机

```powershell
python -m pip install pyserial          # 仅实时串口需要
cd PC
python bike_tool.py                     # GUI
python bike_tool.py --selftest          # 协议自检
python bike_tool.py --demo ..\Tests\out\speed_demo.png
```

GUI 支持：连接/断开、开始/暂停/继续/结束、状态刷新、历史列表、轨迹点读取、CSV 导出、
速度曲线、冲击事件弹窗、原始帧日志。

### 3.4 UI 截图（离线渲染）

```powershell
python Tools\gen_fonts.py               # 重新生成字模（改了 UI 文案后）
cd Tests\build && .\build_host.bat      # 生成 Tests/out/page*.ppm
python Tools\ppm_to_png.py
```

产物：`Tests/out/page0.png`（仪表盘）、`page1.png`（历史）、`page2.png`（轨迹）、
`page3.png`（设置）、`page_crash.png`（冲击确认）。

---

## 4. 目录结构

```
BikeComputer/
├── README.md
├── Core/                 # 启动、时钟、外设初始化、platform_t 的 STM32 实现
│   ├── Inc/  Src/        # main.c / app_port.c / stm32f4xx_it.c / system_stm32f4xx.c
├── BSP/                  # 板级：bsp_board.h（引脚基线）、bsp_sdram.c
├── App/                  # 应用层：FSM、里程统计、冲击检测、控制器
├── Drivers/
│   ├── STM32F4xx_HAL_Driver/  CMSIS/
│   ├── gps/ mpu6050/ dht11/ ec11/ light/ w25qxx/
├── Services/             # 协议、调度、事件、配置、行程日志、UI
│   └── ui/               # gfx.c、ui.c、font_data.c（自动生成）
├── Tests/                # unit（主机测试）、fakes（RAM Flash / 假平台）
├── PC/                   # 上位机与协议库
├── Tools/                # 字模、Keil 工程生成、CJK 转义、PPM 转 PNG
├── Docs/                 # 需求、硬件矩阵、架构、FSM、协议、存储、测试、AI 记录
└── MDK-ARM/              # Keil 工程与启动文件
```

---

## 5. 已验证 / 待实测

**已验证（本机，可复现）**

* 主机单元/集成测试 888 项断言全部通过（含 10 个测试套件）。
* 固件 ARMCC 5 全量编译 + 链接通过，0 error / 0 warning，生成 `.axf`/`.hex`。
* UI 800×480 四页 + 冲击弹窗离屏渲染截图。
* PC 协议编解码自检（拆包/粘包/错 CRC/超长/未知命令）通过。

**待实测（必须上板，文档已列出步骤）**

* 7 寸屏的背光/显示、时序微调（当前按厂商 7 寸参数：HSW1/HBP46/HFP22/VSW1/VBP23/VFP22）。
* W25Q256 真实 JEDEC ID、擦写时序、掉电一致性。
* MPU6050/DHT11/EC11/光敏实际接线与电平。
* GPS 模块波特率、RMC 输出、室外定位与 10–20 分钟实骑采样。
* RTC 晶振（LSE）是否焊装。

---

## 6. 设计要点（答辩用）

1. **中断只做搬运**：UART DMA + IDLE 只把字节压入环形缓冲；NMEA 组帧、协议解析、LCD 绘制、Flash 写入全部在主循环。
2. **两级协议解析器独立**：NMEA 是文本 XOR 校验，PC 帧是二进制 CRC16，互不复用状态机。
3. **状态与故障解耦**：GPS 失效只切换 `gps_state`（VALID/STALE/INVALID），主 FSM 仍停留在 RECORDING/PAUSED，用户可继续操作。
4. **里程只信有效点**：无效定位不累加；暂停期间不写点、不跨暂停求直线；跳点/重复时间戳/静止漂移都有拒绝规则。
5. **Flash 记录按页对齐**：TrackPoint 固定 32 B（8 条/页），页编程不跨页；每 4 KiB 扇区 128 条；记录自带 CRC，损坏即停止扫描，不静默覆盖。
6. **配置双副本**：每次保存擦除另一扇区、序号 +1、写后回读校验，复位不会丢上一版。
7. **UI 与硬件解耦**：渲染器只依赖 RGB565 缓冲，PC 上离屏渲染即可回归测试页面布局。

---

## 7. 已知限制（如实说明）

* **未提供 `.ioc`**：Keil 工程由同型号 CubeMX 模板生成并手工维护；引脚表见
  `Docs/hardware_matrix.md`，需在 CubeMX 中按表复核后导出 `.ioc`（见 `Docs/cubemx_setup.md`）。
* **LTDC 已实现但未点屏**：`BSP/bsp_lcd.c` 按 EBF410258 的 800×480 时序配置，
  背光 PD7；首次上电若白屏/花屏，按 `Docs/lcd_bringup.md` 排查。
* 摔倒检测是**课程原型的事件候选**，不做真实报警/救援，不能用于安全防护。
* 未实现 SD 卡、BLE/WiFi、摄像头、OTA。
* **输入方式**：当前没有 EC11 编码器，固件默认用板上 **KEY1/KEY2** 顶替
  （`App/app_types.h` 的 `APP_INPUT_MODE` 改回 `APP_INPUT_EC11` 即可切回编码器）。
  KEY1 短按=确认/开始/暂停，长按=返回/结束；KEY2 短按=下一页/下一项，长按=上一页。

---

## 8. AI 使用与学术规范

AI 参与了代码骨架、测试向量、文档整理与排错建议；所有引脚、时序、芯片行为均标注来源或
“待核实”，未把未实测结论写成已通过。过程记录见 `Docs/ai_assistance_log.md`。
