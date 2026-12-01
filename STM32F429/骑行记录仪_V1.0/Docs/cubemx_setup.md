# CubeMX 配置对照表与 `.ioc` 说明

## 1. 为什么仓库里没有 `.ioc`

本工程的 Keil 工程由同型号（STM32F429IGTx）CubeMX 模板生成后手工维护，外设初始化写在
`Core/Src/app_port.c` 中，便于逐行讲解与单元测试。**引脚表中仍有“候选/待核实”项**
（EC11、DHT11、光敏、GPS/PC 串口），此时导出的 `.ioc` 会把猜测固化成配置，误导后续维护。

正确做法：按下面表格在 CubeMX 中逐项复核 → 生成 `.ioc` → 用 `USER CODE` 区保留
`app_port.c` 的初始化逻辑（或让 CubeMX 只生成 `MX_xxx_Init`，业务代码不动）。

## 2. 时钟树

| 项 | 值 |
| --- | --- |
| HSE | 25 MHz（核心板晶振） |
| PLL M/N/P/Q | 25 / 360 / 2 / 7 |
| SYSCLK | 180 MHz |
| AHB / APB1 / APB2 | /1 / /4 / /2 → 180 / 45 / 90 MHz |
| Flash latency | 5 WS，电压等级 1 |
| RTC | LSE 32.768 kHz，失败回退 LSI |

## 3. 外设

| 外设 | 模式 | 引脚 | 参数 |
| --- | --- | --- | --- |
| SYS | SWD + SysTick | PA13/PA14 | 1 ms tick |
| USART1 | 异步 115200 8N1 | PA9/PA10 | PC 协议 + 日志，RX 中断 |
| USART3 | 异步 9600 8N1 | PB10/PB11 | GNSS，DMA1_Stream1/Ch4 + IDLE |
| I2C1 | 主机 400 kHz | PB6/PB7 | MPU6050 0x68、EEPROM、AP3216C 0x1E |
| SPI5 | 主机，8 bit，CPOL=0/CPHA=1，预分频 8 | PF7/PF8/PF9 | W25Q256，CS=PF6 软件控制 |
| ADC1 | 12 bit，单通道，软件触发 | PA4（IN4） | 光敏回退通道，84 周期采样 |
| RTC | 24 h，异步 127/同步 255 | PC14/PC15 | 掉电走时，BKP0R 标记已初始化 |
| FMC | SDRAM Bank2，16 bit，9 列/13 行 | 见 `hardware_matrix.md` | SDCLK=HCLK/2，CL=2，刷新 683 |
| LTDC | 800×480 RGB565，PLLSAI 400/6/2 | 24 数据 + CLK/HS/VS/DE | 7 寸 EBF410258，时序见 `bsp_board.h` |
| GPIO | 输入/输出 | PC2/PC3/PC6、PE2、PD7、PH10、PI11 | EC11/DHT11/背光/LED/蜂鸣器 |
| NVIC | 优先级 | — | DMA1_Stream1/USART3 5，USART1 6 |

## 4. 生成工程时的注意事项

1. `Project Manager → Code Generator` 勾选 “Generate peripheral initialization as a pair of
   .c/.h files”，避免全部堆在 `main.c`。
2. `GPIO` 标签与实际网络名一致，便于和原理图对照。
3. 生成后把 `Core/Src/app_port.c` 的自定义初始化合并进 `MX_*_Init`，或保留本仓库结构，
   仅用 CubeMX 校验引脚/时钟，不覆盖业务代码。
4. 每次修改 `.ioc` 后重新编译、重跑主机测试，确认没有破坏 `platform_t` 接口。
5. `.ioc` 与 `MDK-ARM/*.uvprojx` 一起提交，并在 README 记录 CubeMX 版本。

## 5. 与当前代码的差异（避免误解）

* `app_port.c` 手工完成 GPIO 复用、DMA、NVIC 初始化，CubeMX 生成版本会放在 `MX_*_Init` /
  `HAL_*_MspInit` 中，功能等价。
* `BOARD_LCD_ENABLE` 是项目自定义开关，CubeMX 不会生成，需保留。
* `stm32f4xx_hal_conf.h` 已启用 ADC/I2C/SPI/TIM/UART/USART/RTC/LTDC/SDRAM；CubeMX 重新生成时
  要确认这些模块仍被勾选。
