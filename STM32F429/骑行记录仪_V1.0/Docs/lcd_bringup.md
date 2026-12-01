# LCD / LTDC 点屏与排查（已实现，待上板确认）

## 1. 现状

* 屏：野火 **7 寸电容 RGB 屏 EBF410258**，800×480，RGB565/888，触摸 GT911/GT615。
* 代码：`BSP/bsp_lcd.c`（LTDC + PLLSAI + 图层）、`BSP/bsp_sdram.c`（FMC 32 MB）、
  `BSP/bsp_board.h`（时序宏）；`BOARD_LCD_ENABLE` 默认 1。
* UI：`Services/ui/` 直接渲染到 `0xD0000000`，800×480 RGB565，与屏分辨率一致。
* 已通过：Keil 编译链接（0 error/0 warning）；UI 在 PC 上离屏渲染截图验证。
* **未通过**：真实背光/显示、触摸。以下参数来自厂商 `bsp_lcd.c` 与原理图，首次上电按 §4 排查。

## 2. 关键参数

| 项 | 值 | 来源 |
| --- | --- | --- |
| 分辨率 | 800×480 | EBF410258 规格 |
| 像素时钟 | 33.33 MHz（PLLSAI 400 / 6 / 2） | 厂商参考 |
| HSW/HBP/HFP | 1 / 46 / 22 | 厂商 `lcd_param[7寸]` |
| VSW/VBP/VFP | 1 / 23 / 22 | 同上 |
| 极性 | HS/VS 低有效，DE 低有效，PCLK IPC | 厂商参考 |
| 背光 | PD7 高电平点亮 | 底板 J1-33 |
| DISP | 底板 J1-34 悬空（模块内部处理） | 底板原理图 |
| 触摸 | I2C2 PH4/PH5，INT PD13，RST PI8 | 底板 J1 |

## 3. LTDC 引脚（与 `bsp_board.h` 一致）

```
R0..R7: PH2 PH3 PH8 PB0(AF9) PA11 PA12 PB1(AF9) PG6
G0..G7: PE5 PE6 PH13 PG10(AF9) PH15 PI0 PC7 PI2
B0..B7: PE4 PG12 PD6 PG11 PI4 PA3 PB8 PB9
CLK PG7  HS PI10  VS PI9  DE PF10
```

> PB0/PB1/PG10 的 LTDC 复用是 **AF9**，其余是 AF14；写错会黑屏。

## 4. 上电顺序与排查

1. **先不接屏**，串口应打印 `lcd ready 800x480`。若打印 `sdram init failed`，
   先查 SDRAM 引脚/焊接/供电（`sdram_selftest` 会跑 1 MiB）。
2. 接屏，上电：背光应亮（PD7=1）。不亮 → 查 J1-33、背光升压 MP3302（模块 5 V 输入）、
   PD7 是否被其他代码占用。
3. 背光亮但白屏：查 LTDC 时钟（PLLSAI）、`HAL_LTDC_Init` 返回值、帧缓冲地址。
4. 花屏/条纹：查 HBP/HFP/HSW/VBP/VFP、PCLK 频率、SDRAM 自检。
5. 颜色错：确认图层 `LTDC_PIXEL_FORMAT_RGB565`，RGB 位序与 J1 一致。
6. 画面偏移：按屏手册微调 HBP/HFP/VBP/VFP（当前值在手册范围内）。
7. 触摸无反应：本工程未实现 GT911 驱动，属预期；需要时再加 I2C2 驱动。

## 5. 纯色/色条自测（建议先于 UI）

在 `main()` 的 `lcd_init()` 之后临时加：

```c
uint16_t *fb = (uint16_t *)LCD_FRAMEBUFFER_ADDR;
for (uint32_t i = 0; i < 800U * 480U; i++) {
    fb[i] = ((i / 800U) < 160U) ? 0xF800U : (((i / 800U) < 320U) ? 0x07E0U : 0x001FU);
}
```

看到红/绿/蓝三条横带后再跑正常 UI。

## 6. 验收标准

* 纯色/色条稳定 ≥10 min，无撕裂/闪烁。
* UI 四页可切换，中文无缺字，速度/里程/状态刷新不卡顿。
* 拔掉 GPS 后界面仍可操作，显示“未定位/过期”。
* 与 PC 截图逐页对比布局一致（允许颜色/字体渲染差异）。
