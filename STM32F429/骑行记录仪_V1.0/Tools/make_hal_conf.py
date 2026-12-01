import io

src = r"C:\Users\李渊昊\Desktop\lyh\I2C\Core\Inc\stm32f4xx_hal_conf.h"
dst = r"C:\Users\李渊昊\Desktop\lyh\BikeComputer\Core\Inc\stm32f4xx_hal_conf.h"
text = io.open(src, encoding="utf-8").read()
for mod in ["SDRAM", "LTDC", "SPI", "TIM", "UART", "USART", "RTC"]:
    text = text.replace("/* #define HAL_%s_MODULE_ENABLED */" % mod,
                        "#define HAL_%s_MODULE_ENABLED" % mod)
io.open(dst, "w", encoding="utf-8", newline="\n").write(text)
print("written", dst)
