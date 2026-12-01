# 硬件矩阵与引脚核验（V2.0，已按原理图核对）

来源（按优先级）：

1. `野火_F429挑战者_核心板_原理图_V2.1.pdf`（B2B 连接器 CN1：MCU 端口 ↔ 网络名）
2. `野火_F429_F767_H743挑战者_底板_原理图_V2.0_2024.pdf`（CN1/CN2、液晶 J1、触摸、MPU、DHT11）
3. `野火F429挑战者V2开发板_IO分配表.xlsx`（板载功能互斥）
4. `2-配套程序_接线说明/MCU参考/4.3_5_7寸兼容/F429_V2/User/{lcd,sdram}`（厂商参考初始化）
5. 7 寸屏资料：`EBF410258V1R0`（800×480 RGB，GT911/GT615 触摸，2×19 排针 J4）

> 状态说明：**“已核对”= 来自原理图/IO 表/厂商代码；“代码已配置”= 已写入本工程；
> “待上板”= 还没有实测波形/显示结果。** 本轮已把 LCD/SDRAM 完整实现，但仍需上板确认。

## 1. 总表

| 功能 | 器件 | 接口 | 引脚 | 依据 | 状态 |
| --- | --- | --- | --- | --- | --- |
| MCU | STM32F429IGT6 | LQFP176 | — | 核心板 V2.1 | 已核对 |
| 调试 | SWD | PA13/PA14 | — | 原理图 | 已核对 |
| 晶振 | HSE 25 MHz | PH0/PH1 | — | 核心板 | 已核对 |
| LCD | 7" EBF410258 | LTDC RGB888（本工程 RGB565） | 见 §2 | 原理图 + 厂商 bsp_lcd | **代码已配置，待上板** |
| SDRAM | W9825G6KH 32 MB | FMC Bank2 | 见 §3 | 核心板/规格书 | **代码已配置，待上板** |
| GNSS | ebf410198（NEO-6M 类） | USART3 | PB10 TX / PB11 RX | 原理图空闲引脚 | **代码已配置，待接线** |
| PC 通信 | CH340 | USART1 | PA9 TX / PA10 RX | 底板原理图 J80/J81 | 已核对 |
| IMU | MPU6050（板载） | I2C1 | PB6 SCL / PB7 SDA；INT PI1 | 核心板 + 底板 | 已核对 |
| 存储 | W25Q256JV | SPI5 | PF6 CS / PF7 SCK / PF8 MISO / PF9 MOSI | 核心板 | 已核对 |
| 温湿度 | DHT11（板载接口） | 单总线 | PE2 | 底板 CN2-21 | 已核对 |
| 光照 | AP3216C（板载三合一） | I2C1 | PB6/PB7，7 位地址 0x1E；ADC PA4 仅作回退 | 底板 U14 | **已实现，待上板** |
| 编码器 | EC11（外部，暂缺） | GPIO | 未接；暂用板载 KEY1/KEY2 代替 | `APP_INPUT_MODE` | 临时方案 |
| 触摸 | GT911/GT615 | I2C2 | PH4 SCL / PH5 SDA；INT PD13；RST PI8 | 底板 J1 | 未实现（EC11 已够用） |
| 状态灯 | RGB LED | GPIO | PH10（R） | IO 表 | 已核对 |
| 蜂鸣器 | 有源 | GPIO | PI11 | IO 表 | 已核对 |
| 按键 | KEY1/KEY2 | GPIO | PA0 / PC13（低有效） | 底板 CN2 | 已核对 |
| RTC | 内部 + LSE | PC14/PC15 | — | 核心板 | 待测 |

## 2. LCD / LTDC 引脚（J1 2×19，7 寸 EBF410258）

数据位（24 位全接，本工程配置为 RGB565，低位数不关心）：

| 信号 | MCU | 信号 | MCU | 信号 | MCU |
| --- | --- | --- | --- | --- | --- |
| R0 | PH2 | G0 | PE5 | B0 | PE4 |
| R1 | PH3 | G1 | PE6 | B1 | PG12 |
| R2 | PH8 | G2 | PH13 | B2 | PD6 |
| R3 | PB0 (AF9) | G3 | PG10 (AF9) | B3 | PG11 |
| R4 | PA11 | G4 | PH15 | B4 | PI4 |
| R5 | PA12 | G5 | PI0 | B5 | PA3 |
| R6 | PB1 (AF9) | G6 | PC7 | B6 | PB8 |
| R7 | PG6 | G7 | PI2 | B7 | PB9 |

控制与电源：

| 信号 | MCU/连接 | 说明 |
| --- | --- | --- |
| PCLK | PG7 | 33.33 MHz（PLLSAI 400/6/2） |
| HSYNC | PI10 | 低有效 |
| VSYNC | PI9 | 低有效 |
| DE | PF10 | 低有效 |
| BL | PD7 | 背光使能（高亮） |
| DISP | 底板 J1-34 悬空 | 模块内部处理；代码仍把 PD4 置高（NAND RE 无效，安全） |
| 触摸 SCL/SDA | PH4/PH5 | I2C2，本工程未启用 |
| 触摸 INT/RST | PD13 / PI8 | 本工程未启用 |

时序（厂商 `bsp_lcd.c` 7 寸参数，RGB565 @33 MHz）：

| 参数 | HSW | HBP | HFP | VSW | VBP | VFP |
| --- | --- | --- | --- | --- | --- | --- |
| 值 | 1 | 46 | 22 | 1 | 23 | 22 |

分辨率 800×480，刷新约 60 Hz；若画面偏移/花屏，优先核对这三个文件：
`BSP/bsp_board.h`（时序宏）、`BSP/bsp_lcd.c`（PLLSAI/极性）、`Docs/lcd_bringup.md`。

## 3. FMC / SDRAM（W9825G6KH，32 MB @ 0xD0000000）

| 信号 | 引脚 | 信号 | 引脚 |
| --- | --- | --- | --- |
| A0..A5 | PF0..PF5 | D0..D3 | PD14, PD15, PD0, PD1 |
| A6..A9 | PF12..PF15 | D4..D12 | PE7..PE15 |
| A10..A12 | PG0..PG2 | D13..D15 | PD8, PD9, PD10 |
| BA0/BA1 | PG4/PG5 | NBL0/NBL1 | PE0/PE1 |
| SDCLK | PG8 | SDNWE | PC0 |
| SDNCAS | PG15 | SDNRAS | PF11 |
| SDNE1 | PH6 | SDCKE1 | PH7 |

配置：13 行 / 9 列 / 4 Bank / 16 bit / CL2，SDCLK=HCLK/2=90 MHz，刷新计数 683。
帧缓冲 `0xD0000000`，800×480×2 = 768 000 B，占 32 MB 的 2.4%。

## 4. 串口与模块接线（底板 CN4/CN5 为 2.54 mm 双排针，可直接用杜邦线）

底板把 MCU 引脚全部引到 **CN4 / CN5（2×40，2.54 mm）**，GPS/EC11 不需要焊线。

| 模块 | 模块引脚 | 接到（排针脚号） | MCU 端口 | 备注 |
| --- | --- | --- | --- | --- |
| GPS ebf410198 | VCC | CN5-76（5V）或 CN5-75（3V3） | — | 看模块丝印：带稳压用 5V，裸模块用 3V3 |
| | GND | CN5-79/80 | GND | 必须共地 |
| | TX | **CN4-1** | **PB11 / USART3_RX** | 模块发 → MCU 收 |
| | RX | **CN5-64** | **PB10 / USART3_TX** | 可只接 TX/GND |
| | PPS（如有） | 不接 | — | 本工程不用 |
| CH340 | USB | PC | PA9/PA10 | USART1 115200 |
| EC11 | A | **CN5-15** | PC2 | 另一端接 GND，内部上拉 |
| | B | **CN5-41** | PC3 | 同上 |
| | SW | **CN5-16** | PC6 | 按下接 GND |
| | GND | CN5-79/80 | GND | |
| 光敏模块（可选） | AO | CN5-25 | PA4 / ADC1_IN4 | 板上 AP3216C 正常时不需要 |
| | VCC/GND | CN5-75 / GND | 3.3 V | 不要接 5 V 到 ADC |

> CN4-1（PB11）在左上角，CN5-64（PB10）在右侧中下部；排针丝印有 1/2…80 编号。
> PB11 同时是以太网 RMII_TX_EN（LAN8720 输入）；本工程不启用 ETH，接 GPS 无影响。
>
> **实物丝印说明**：底板两排 2×40 排针旁印的是**端口名**（PA0、PB6、PB11…），
> 不一定印 CN4/CN5。直接按端口名找脚即可；P 开头是 GPIO 端口，不是排针编号。

> PB11 同时是以太网 RMII_TX_EN（LAN8720）。本工程不使用以太网；若后续启用 ETH，
> 需要把 GPS 改到其他 UART（例如牺牲 LCD 的 B2/PD6 用 USART2，或改 USART1 共用）。

## 5. 复用冲突检查（与本工程相关）

| 资源 | 冲突 | 处理 |
| --- | --- | --- |
| PB0/PB1 | 既是 LTDC R3/R6，又是 LED/其他 | LED 改用 PH10 |
| PD6 | LTDC B2；若用 USART2_RX 会冲突 | 本工程 GPS 用 USART3，避免冲突 |
| PC7 | LTDC G6 与 USART6_RX 冲突 | GPS 不用 USART6 |
| PA9/PA10 | CH340 与 DCMI_D0/D1 | 只做串口 |
| PB10/PB11 | USART3 与 ETH RMII | 不用 ETH |
| PE2 | DHT11 与 TRACECLK | 不用 ETM |
| PH10/PH11/PH12 | LED 与 DCMI_D1..D3 | 不用摄像头 |
| PI1 | MPU INT 与 DCMI_D8 | 不用摄像头 |
| PA4 | 光敏 ADC 与 DCMI_HS | 不用摄像头 |
| PC2/PC3 | EC11 与 ADC/I2S | 不用音频/ADC 输入 |

## 6. 上板顺序（建议）

1. 只接 SWD + USB 串口，确认启动打印与 `GET_INFO`。
2. 读 MPU `WHO_AM_I`（0x68）、W25Q256 JEDEC（EF 40 19）。
3. 接 7 寸屏：先看背光是否亮（PD7），再跑纯色/UI。
4. 接 GPS：先用 USB-TTL 抓 5 条 RMC，再接到 PB11/PB10，确认 9600 波特率。
5. 接 EC11/光敏，确认事件与 ADC 读数。
6. 最后做 10–20 分钟室外记录与导出。
