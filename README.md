# 嵌入式学习仓库

从 STM32F429 裸机起步 → FreeRTOS → 嵌入式 Linux 驱动 / BSP 方向的学习记录。
每个工程都按同一套做法：**能抽成纯 C 的部分就抽出来，在 PC 上先测通，再上板**。

---

## 开发环境

| 项目 | 内容 |
|---|---|
| 开发板 | 野火 STM32F429 挑战者 V2（STM32F429IGT6，Cortex-M4F @180MHz，1MB Flash，192KB SRAM）|
| 屏幕 | 7 寸 RGB LCD（EBF410258，LTDC + SDRAM 帧缓冲）|
| 工具链 | STM32CubeMX + Keil MDK5 + ST-LINK |
| 调试串口 | USART1 @ 115200-8-N-1（板载 CH340）|
| 库 | StdPeriph（早期工程）与 CubeF4 HAL（CubeMX 工程）并存 |

---

## 仓库地图

```
嵌入式文件夹/
├── README.md          本文件（总索引）
├── NOTES.md           常用命令备忘（本地，不入库）
├── STM32F429/         ★ 主线：全部 STM32 工程
├── 笔记/              课堂讲义、学习待办（入库）
├── 考核提交材料/       各次作业的验收材料（入库）
├── 复古拨盘电话/       一个硬件改造项目的设计文档（入库）
├── 内部/              协作要求、项目想法、模拟器方案（本地，不入库）
└── FSM_STM32F429_代码与阶段任务包/   FSM 教学资料 + 课件 PPT（本地，不入库）
```

---

## STM32F429/ 工程清单

### 主线项目

| 工程 | 内容 | 关键点 | 状态 |
|---|---|---|---|
| **`Template_LCD`** | 7 寸屏底座 + `gfx` 图形库 | LTDC / SDRAM 帧缓冲 / 圆角与文字绘制，后面所有屏相关工程的起点 | ✅ |
| **`Game_LCD`** | ★ 姿态感知交互游戏，12 关 | MPU6050 倾斜控制、触摸、状态机；配套的屏幕预览器第一个使用者 | ✅ |
| **`GPS_Test`** | ATGM332D NMEA 解析 + 定位状态机 | RMC/GGA/GSV 解析、异或校验、多星座卫星数合并；**120 项 PC 单测，只用真实抓包数据** | ✅ |
| **`SD_Test`** | SDIO 卡初始化与块读写 | 1-bit 轮询、CLKDIV 从 399kHz 降到 17.1MHz、ACMD41/CMD8 的 CRC 特殊处理 | ✅ |
| **`FreeRTOS_Test`** | FreeRTOS v11.3.1 集成（StdPeriph）| 4 任务 + 队列 + 互斥量 + 软件定时器 + 栈水位；DWT 延时替代被内核占用的 SysTick | ✅ |
| **`IAP_OTA`** | ★ 固件维护与远程升级 | Bootloader + APP v1.0/v1.1 三个 Keil 工程、YMODEM 接收状态机、32 字节 Manifest、CRC32；**89 + 10 项 PC 单测**，含 PC/MCU 互验 | ✅ |
| **`FreeRTOS_实践01`** | 课程作业：FreeRTOS 两任务工程 | CubeMX 目录结构、CMSIS-RTOS2、HAL 时基挪到 TIM6；4 个实验做成编译开关；附 Bug 记录表 | ✅ 待上板截图 |
| **`骑行记录仪_V1.0`** | 骑行数据采集与可视化记录系统 | 分层 Core/BSP/Drivers/Services/App、四页 UI、GPS+MPU6050+DHT11+AP3216C、串口协议、主机端 PC 工具 | ✅ |

### 课程基础外设练习（CubeMX 生成）

| 工程 | 内容 |
|---|---|
| `ADC_Test` | 光敏电阻 + ADC + DMA（含 OLED）|
| `DHT11_Test` | 单总线温湿度：微秒级时序 + DWT 计时 + 阈值报警 |
| `I2C_test` | AT24C02 EEPROM（页写入分页）+ SSD1306 OLED |
| `LED_Key_Control` | RGB 三色灯 + 按键：寄存器级 GPIO、EXTI 中断 |
| `TIM_Test` | 定时器：TIM6 定时中断 |
| `UART_Test` | 串口：阻塞 → 中断 → DMA + 空闲中断 |
| `UART_Cmd_LED` | 串口命令控制 LED |
| `light0.0.1` | 早期测试工程（保留记录）|

### PC 端可跑的纯 C 练习

| 工程 | 内容 |
|---|---|
| `C_Basics` | C 语言练习：指针、结构体、链表 |
| `RingBuffer` | 环形缓冲 + PC 测试 |
| `I2C_PC_Test` | `I2C_test` 里 EEPROM 分页算法的 PC 模拟器 |
| `Game_BSP` | MPU6050 驱动早期草稿 |

### 历史归档

`Game/` —— 早期 HAL 版游戏，已被 `Game_LCD` 取代，保留作记录。

---

## 作业与提交索引

| 作业 | 代码在哪 | 提交材料在哪 | 交付物 |
|---|---|---|---|
| **FSM 专题 T01** | — | `考核提交材料/FSM专题/T01/` | 状态词典 / 事件字典 / 转换表 / 状态图 / 验收推演记录 |
| **姿态感知交互游戏** | `STM32F429/Game_LCD/` | `考核提交材料/姿态感知游戏/` | 引脚表与测试记录 / 说明 / 验收前必读 |
| **IAP / OTA**（固件维护与远程升级）| `STM32F429/IAP_OTA/` | `STM32F429/IAP_OTA/dist/` | `Bootloader.hex`、`app_v1.0.bin`、`app_v1.1.bin`、两个 `.map`、`map_evidence.txt` |
| **工程实践01**（FreeRTOS 构建）| `STM32F429/FreeRTOS_实践01/Proj01/` | 同目录上一级 | Keil 工程、`Bug记录表.md`、运行截图（待补）|

> 提交用压缩包在根目录：`IAP-F429-2026-01_IAP_OTA_提交.zip`、`FreeRTOS01_提交.zip`（`.zip` 不入库）。

---

## 配套工具

### EmbeddedScreenPreview · 嵌入式屏幕预览器

**[github.com/ZhaoBuyan/EmbeddedScreenPreview](https://github.com/ZhaoBuyan/EmbeddedScreenPreview)** （MIT，独立仓库）

在 Windows 上预览"往 RGB565 帧缓冲里画像素"的嵌入式项目 —— 选中项目文件夹就能实时看到画面，**不用烧录、不用接板子**。

| 能力 | 说明 |
|---|---|
| 适配器插件 | 每个项目编一个几十行的 DLL（导出 5 个 `Pv_*` 函数），原有绘制代码一行不改 |
| 热重载 | 重编 DLL 后按 `R` 立刻生效 |
| 模拟输入 | 倾斜（WASD）、触摸（鼠标）、温度/湿度/光照/气压/距离/电压 |
| SDRAM 带宽模型 | 复现真实硬件上"像素时钟过高导致花屏"的横向条纹 |
| 调试辅助 | 帧率/带宽叠加、截图、暂停、离屏导出 BMP |

本仓库的 `STM32F429/Game_LCD` 和 `Template_LCD` 都用它做界面迭代。

---

## 学习进度

图例：⬜ 未开始 ｜ 🔄 进行中 ｜ ✅ 已完成

### C 语言与操作系统地基

| 内容 | 状态 |
|---|---|
| 指针与内存、结构体与位操作 | ✅ |
| 函数指针、手写数据结构（链表 / 环形缓冲）| ✅ |
| OSTEP（进程 / 地址空间 / 并发）| 🔄 |

### STM32F429 裸机 → FreeRTOS

| 内容 | 状态 |
|---|---|
| GPIO 寄存器操作、非阻塞定时、按键消抖、EXTI | ✅ |
| TIM 定时中断、UART 阻塞→中断→DMA+空闲中断 | ✅ |
| PWM 输出（呼吸灯）| ⬜ |
| UART 环形缓冲（MCU 侧）| 🔄 只在 PC 上做过 |
| 传感器：DHT11（单总线）、MPU6050、AP3216C | ✅ |
| I2C：AT24C02 + SSD1306 | ✅ |
| ADC / DMA；DAC | ADC ✅ / DAC ⬜ |
| SPI（W25Q256 驱动已具备，未做独立工程）| 🔄 |
| **FreeRTOS：任务 / 优先级 / 栈 / 队列 / 互斥量 / 软件定时器** | ✅ |
| 综合项目（姿态游戏 / GPS / SD / IAP-OTA / 骑行记录仪）| ✅ |

---

## 约定

1. **每个工程目录下都有 `README.md`**：写了做了什么 / 现象 / 遇到的问题 / 解决过程 / 关键点。
2. **能测的先在 PC 上测**：GPS 的 NMEA 解析、IAP 的 YMODEM 与 Manifest、RingBuffer 都是纯 C 模块，用 gcc 编出来跑单测，不依赖板子。
3. **测试数据只用真实抓包**，不编造。
4. `NOTES.md` 放常用命令（git 双远程推送、gcc 测试环境等），本地保留不入库。
5. 以下目录**只在本地**，不进 git：`内部/`、`FSM_STM32F429_代码与阶段任务包/`、`NOTES.md`、所有 `.zip`、`FreeRTOS-LTS/`（AWS 官方发行包，94 MB）、编译产物。
