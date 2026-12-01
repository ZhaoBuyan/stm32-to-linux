# 测试报告（V1.0）

日期：2026-11-10 ｜ 代码版本：本仓库当前提交 ｜ 环境：Windows 11，MSVC 2022（19.4x），
Keil MDK 5.43a / ARMCC 5.06，Python 3.14。

> 结论：**应用层与驱动算法在 PC 上可复现验证；固件可 0 error/0 warning 编译链接。
> 涉及真实电气特性的项目（LTDC、W25Q256、MPU/DHT/EC11 实物、GNSS 室外）尚未上板，
> 本文不把它们写成“已通过”。**

## 1. 测试分层

| 层 | 方法 | 证据 |
| --- | --- | --- |
| 纯软件单元测试 | MSVC 编译，输入向量 + 断言 | 888 项断言，0 失败；`Tests/build/out.txt` |
| 固件构建 | Keil UV4 命令行全量编译链接 | 0 error / 0 warning，`.axf`/`.hex` |
| UI 离屏渲染 | 800×480 RGB565 → PPM → PNG | `Tests/out/page*.png` |
| 上位机协议 | Python 同构编解码 + 自检 | `bike_tool.py --selftest`，0 失败 |
| 实验台联调 | 真实 MCU、屏幕、传感器 | **未执行**（见 §6） |
| 室外实测 | 步行/推行 10–20 min | **未执行**（见 §6） |

## 2. 主机测试覆盖

命令：

```powershell
cd Tests\build
.\build_host.bat
```

结果：

```
checks: 888, failures: 0
RESULT: PASS
```

| 套件 | 覆盖内容 | 代表用例 |
| --- | --- | --- |
| services | 环形缓冲回绕/满、事件队列溢出、调度器周期与 tick 回绕 | 7 字节环写 5+2；400 ms 跨回绕 |
| time | UTC↔日期、闰年、格式化 | 2024-02-29、1970–2027 往返 200+ 次 |
| nmea | 标准 RMC、GNRMC、南/西半球、V 状态、缺日期、越界纬度、错校验、逐字节、粘包、溢出恢复 | `$GPRMC,…,W*6A` 真实样例 |
| protocol | 编解码、逐字节、粘包、错 CRC、Len=65、噪声、A5 A5 5A、错版本、半帧超时、响应位 | 10 类异常 |
| stats | Haversine、累计里程、重复时间戳、跳点、暂停跨段、静止漂移、均速/配速 | 0.001° ≈ 111.19 m |
| fsm | 全部合法迁移、非法事件、GPS 事件不改状态、FAULT 清除 | 16 步全路径 |
| storage | 配置双副本/回退、行程、摘要、分块读、重启、掉电恢复、跨扇区、15 槽轮换、事件日志 | 210 点跨扇区写入 |
| ui | 四页渲染、非纯色校验、冲击弹窗、Toast | 800×480 × 6 张 |
| app | GNSS→FSM→Flash→协议→UI 全链路；重启持久化；GPS 过期不故障；冲击确认；未知命令 | 真实 RMC 序列 + 假平台 |
| sensors | EC11 正交/抖动/短按/长按、DHT 解码/校验/越界、AP3216C 光照/失效回退、冲击阈值/抑制、MPU 读/失联 | 4 步一档、2.5 g 候选 |

## 3. 关键异常用例（对应任务书 T01–T10）

| 编号 | 任务书要求 | 本项目验证 | 状态 |
| --- | --- | --- | --- |
| T01 | 上电自检、错误码可查 | 自检结果进 `GET_STATUS.flags` 与 UI | 逻辑通过；上板待测 |
| T02 | 合法 RMC 的字段/速度/校验 | 12 组向量 + 端到端 | **通过（软件）** |
| T03 | 错校验、V、长时间不更新 | 单测 + 过期状态机 | **通过（软件）** |
| T04 | 连续旋转/快速按压 | 抖动抑制、4 步一档、长按一次 | **通过（仿真）** |
| T05 | 开始→暂停→恢复→结束 | 端到端 + FSM 全路径 | **通过（软件）** |
| T06 | 拆包/连包/错 CRC/超长 | 协议 10 类异常 | **通过（软件）** |
| T07 | 擦写/跨页/重启读取 | RAM Flash 仿真（页/扇区约束） | 软件通过；实物待测 |
| T08 | 拔 GPS / I²C 错误 | 假平台断线用例 | 软件通过；实物待测 |
| T09 | 室外 10–20 min | 未执行 | **未完成** |
| T10 | 代码答辩 | 架构/FSM/协议/存储文档 + 本文 | 文档就绪 |

## 4. 固件构建结果

```
Build target 'BikeComputer'
Program Size: Code=48400  RO-data=13524  RW-data=52  ZI-data=13420
"BikeComputer\BikeComputer.axf" - 0 Error(s), 0 Warning(s)
```

* 工具链：ARMCC 5.06（`--c99`），器件 STM32F429IGTx，HSE 25 MHz，SYSCLK 180 MHz。
* 产物：`MDK-ARM/BikeComputer/BikeComputer.axf`、`.hex`（约 160 KiB）。
* `BOARD_LCD_ENABLE=1`：包含 FMC/SDRAM + LTDC + 7 寸 800×480 时序；显示效果待上板。

## 5. 上位机自检

```
python bike_tool.py --selftest
selftest failures: 0
```

覆盖：帧布局、CRC 范围、逐字节、两帧连发、错 CRC 恢复、Len>64、38 B 状态解码。
`--demo` 生成的合成速度曲线用于验证 CSV/绘图链路（`Tests/out/speed_demo.png`），
**不是实骑数据**。

## 6. 上板实测记录（2026-11-17，野火 F429 挑战者 V2.1 + 7 寸 EBF410258）

| 项目 | 结果 | 证据 |
| --- | --- | --- |
| 串口启动/分段日志 | 通过，`[1]…[6]` 与 ready | 串口日志（提交包） |
| LCD 800×480 / 四页 UI | 通过，背光正常、不闪（双缓冲） | 屏照片 |
| W25Q256 | 通过，`flash id=EF4019` | 串口日志 |
| 板载 KEY1/KEY2 | 通过，短按开始/暂停、长按结束（已修长按重复触发） | 演示 |
| DHT11 | 通过，温度/湿度随手指加热变化 | 屏照片 |
| MPU6050 | 通过，倾斜/晃动姿态变化，拍击触发冲击确认 | 演示 |
| AP3216C 光照 | 通过，遮挡前后百分比变化（相对档位） | 串口/屏照片 |
| GPS RMC | 通过，能收到并解析 RMC；室内显示“未定位”，室外定位 | 串口日志/照片 |

仍然建议在答辩前补：室外 10–20 分钟完整记录、导出 CSV、记录断电重读证据。

## 7. 复现步骤

```powershell
# 1) 主机测试
cd Tests\build; .\build_host.bat

# 2) UI 截图
python Tools\gen_fonts.py
python Tools\ppm_to_png.py

# 3) 固件
#    打开 MDK-ARM/BikeComputer.uvprojx Build，或：
#    UV4.exe -b MDK-ARM/BikeComputer.uvprojx -j0 -o build.log

# 4) 上位机
cd PC; python bike_tool.py --selftest
```

## 8. 缺陷与限制记录

| ID | 现象 | 处理 |
| --- | --- | --- |
| D01 | 20 B 轨迹记录跨 256 B 页，仿真写入失败 | 改为 32 B 页对齐记录，容量 32,640 点/槽 |
| D02 | 摘要解码把 header 的 `start_utc` 覆盖为 0 | 删除覆盖赋值，历史时间正确 |
| D03 | 首次 RTC 校时不触发（`rtc_sync_ms=0`） | 条件改为“从未校时或超 60 s” |
| D04 | 4 点/帧历史块超过 64 B 载荷，设备不回包 | 限制 3 点/帧（50 B），PC 端同步 |
| D05 | 冲击检测首次事件被 15 s 抑制窗口挡住 | `last_event_ms==0` 视为“从未触发” |
| D06 | UTF-8 中文字符串导致 ARMCC 报 missing quote | 工具 `escape_cjk.py` 把字符串转八进制转义 |
| D07 | 配置回读用 `memcmp` 比较结构体（填充风险） | 改逐字段比较 |
| D08 | 状态页首行被表头遮挡、设置页底部文字溢出 | 调整布局并重新截图确认 |
| D09 | 上板后 LED 慢闪但串口无输出、传感器全无响应 | 手写初始化未实现 `HAL_*_MspInit`，**USART1/USART3/I2C1/SPI5/ADC1 外设时钟从未使能**；在各 `*_init()` 增加 `__HAL_RCC_*_CLK_ENABLE()`，并加分段启动打印 |
| D10 | 启动后 LED 爆闪（HardFault） | `ui_model_t` 约 1.5 KiB 放在栈上，而启动文件 `Stack_Size` 仅 1 KiB；改为 8 KiB |
| D11 | W25Q256 检测失败（id=FFFFFF） | `port_spi` 对只写命令传 `rx=NULL`，`HAL_SPI_TransmitReceive` 拒绝执行，命令字节未发出；改为始终传有效接收缓冲 |
| D12 | 串口日志夹杂 `00`、行尾只有 `0D` | 打印长度按字符数手算，含/漏了 `\0`/`\n`；统一改用 `strlen` |
| D13 | W25Q256 检测仍失败（id=000000），但底层单步探测 `raw=EF4019` | `HAL_SPI_TransmitReceive` 在本板/HAL 组合下不可靠；`port_spi` 改为按需 `HAL_SPI_Transmit` + `HAL_SPI_Receive` 分步传输 |
