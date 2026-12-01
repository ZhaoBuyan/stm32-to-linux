"""Generate the Keil MDK project for BikeComputer from the CubeMX template.

The I2C_App.uvprojx of the same MCU is used as the template so device, flash
algorithm and debugger settings stay valid; only the file groups, include paths
and output names are replaced.
"""
from __future__ import annotations

import io
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEMPLATE = os.path.join(os.path.dirname(ROOT), "I2C", "MDK-ARM", "I2C_App.uvprojx")
OUT = os.path.join(ROOT, "MDK-ARM", "BikeComputer.uvprojx")

GROUPS = [
    ("Application/MDK-ARM", [("startup_stm32f429xx.s", 2, "startup_stm32f429xx.s")]),
    ("Application/User/Core", [
        ("main.c", 1, r"..\Core\Src\main.c"),
        ("stm32f4xx_it.c", 1, r"..\Core\Src\stm32f4xx_it.c"),
        ("app_port.c", 1, r"..\Core\Src\app_port.c"),
        ("system_stm32f4xx.c", 1, r"..\Core\Src\system_stm32f4xx.c"),
    ]),
    ("Application/BSP", [
        ("bsp_sdram.c", 1, r"..\BSP\bsp_sdram.c"),
        ("bsp_lcd.c", 1, r"..\BSP\bsp_lcd.c"),
        ("bsp_board.h", 5, r"..\BSP\bsp_board.h"),
    ]),
    ("Application/App", [
        ("app_controller.c", 1, r"..\App\app_controller.c"),
        ("trip_fsm.c", 1, r"..\App\trip_fsm.c"),
        ("trip_stats.c", 1, r"..\App\trip_stats.c"),
        ("app_config.c", 1, r"..\App\app_config.c"),
        ("crash_detect.c", 1, r"..\App\crash_detect.c"),
    ]),
    ("Application/Drivers", [
        ("nmea.c", 1, r"..\Drivers\gps\nmea.c"),
        ("mpu6050.c", 1, r"..\Drivers\mpu6050\mpu6050.c"),
        ("dht11.c", 1, r"..\Drivers\dht11\dht11.c"),
        ("ec11.c", 1, r"..\Drivers\ec11\ec11.c"),
        ("light.c", 1, r"..\Drivers\light\light.c"),
        ("ap3216c.c", 1, r"..\Drivers\light\ap3216c.c"),
        ("w25qxx.c", 1, r"..\Drivers\w25qxx\w25qxx.c"),
    ]),
    ("Application/Services", [
        ("protocol.c", 1, r"..\Services\protocol.c"),
        ("config_store.c", 1, r"..\Services\config_store.c"),
        ("trip_store.c", 1, r"..\Services\trip_store.c"),
        ("event_store.c", 1, r"..\Services\event_store.c"),
        ("event_queue.c", 1, r"..\Services\event_queue.c"),
        ("scheduler.c", 1, r"..\Services\scheduler.c"),
        ("ringbuf.c", 1, r"..\Services\ringbuf.c"),
        ("util_crc.c", 1, r"..\Services\util_crc.c"),
        ("util_time.c", 1, r"..\Services\util_time.c"),
    ]),
    ("Application/UI", [
        ("ui.c", 1, r"..\Services\ui\ui.c"),
        ("gfx.c", 1, r"..\Services\ui\gfx.c"),
        ("font_data.c", 1, r"..\Services\ui\font_data.c"),
    ]),
    ("Drivers/STM32F4xx_HAL_Driver", [
        ("stm32f4xx_hal.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal.c"),
        ("stm32f4xx_hal_cortex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_cortex.c"),
        ("stm32f4xx_hal_dma.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_dma.c"),
        ("stm32f4xx_hal_dma_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_dma_ex.c"),
        ("stm32f4xx_hal_exti.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_exti.c"),
        ("stm32f4xx_hal_flash.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_flash.c"),
        ("stm32f4xx_hal_flash_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_flash_ex.c"),
        ("stm32f4xx_hal_flash_ramfunc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_flash_ramfunc.c"),
        ("stm32f4xx_hal_gpio.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_gpio.c"),
        ("stm32f4xx_hal_i2c.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_i2c.c"),
        ("stm32f4xx_hal_i2c_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_i2c_ex.c"),
        ("stm32f4xx_hal_pwr.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_pwr.c"),
        ("stm32f4xx_hal_pwr_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_pwr_ex.c"),
        ("stm32f4xx_hal_rcc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rcc.c"),
        ("stm32f4xx_hal_rcc_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rcc_ex.c"),
        ("stm32f4xx_hal_spi.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_spi.c"),
        ("stm32f4xx_hal_tim.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_tim.c"),
        ("stm32f4xx_hal_tim_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_tim_ex.c"),
        ("stm32f4xx_hal_uart.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_uart.c"),
        ("stm32f4xx_hal_usart.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_usart.c"),
        ("stm32f4xx_hal_adc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_adc.c"),
        ("stm32f4xx_hal_adc_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_adc_ex.c"),
        ("stm32f4xx_hal_rtc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rtc.c"),
        ("stm32f4xx_hal_rtc_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_rtc_ex.c"),
        ("stm32f4xx_hal_ltdc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_ltdc.c"),
        ("stm32f4xx_hal_ltdc_ex.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_ltdc_ex.c"),
        ("stm32f4xx_hal_sdram.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_hal_sdram.c"),
        ("stm32f4xx_ll_fmc.c", 1, r"..\Drivers\STM32F4xx_HAL_Driver\Src\stm32f4xx_ll_fmc.c"),
    ]),
]

INCLUDES = ";".join([
    "../Core/Inc",
    "../BSP",
    "../App",
    "../Services",
    "../Services/ui",
    "../Drivers/gps",
    "../Drivers/mpu6050",
    "../Drivers/dht11",
    "../Drivers/ec11",
    "../Drivers/light",
    "../Drivers/w25qxx",
    "../Drivers/STM32F4xx_HAL_Driver/Inc",
    "../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy",
    "../Drivers/CMSIS/Device/ST/STM32F4xx/Include",
    "../Drivers/CMSIS/Include",
])


def group_xml(name, files):
    out = ["        <Group>", "          <GroupName>%s</GroupName>" % name, "          <Files>"]
    for fname, ftype, fpath in files:
        out += [
            "            <File>",
            "              <FileName>%s</FileName>" % fname,
            "              <FileType>%d</FileType>" % ftype,
            "              <FilePath>%s</FilePath>" % fpath,
            "            </File>",
        ]
    out += ["          </Files>", "        </Group>"]
    return "\n".join(out)


def main():
    text = io.open(TEMPLATE, encoding="utf-8").read()
    text = text.replace("<TargetName>I2C_App</TargetName>",
                        "<TargetName>BikeComputer</TargetName>")
    text = text.replace("<OutputDirectory>I2C_App\\</OutputDirectory>",
                        "<OutputDirectory>BikeComputer\\</OutputDirectory>")
    text = text.replace("<OutputName>I2C_App</OutputName>", "<OutputName>BikeComputer</OutputName>")

    text, n = re.subn(r"<IncludePath>\.\./Core/Inc[^<]*</IncludePath>",
                      "<IncludePath>%s</IncludePath>" % INCLUDES, text, count=1)
    if n != 1:
        raise SystemExit("include path replacement failed")

    start = text.index("      <Groups>")
    end = text.index("      </Groups>") + len("      </Groups>")
    groups = "      <Groups>\n" + "\n".join(group_xml(nm, f) for nm, f in GROUPS) + "\n      </Groups>"
    text = text[:start] + groups + text[end:]

    io.open(OUT, "w", encoding="utf-8", newline="\n").write(text)
    print("written", OUT)


if __name__ == "__main__":
    main()
