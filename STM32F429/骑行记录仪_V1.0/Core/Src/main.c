#include "main.h"

#include <stdio.h>
#include <string.h>

#include "app_controller.h"
#include "app_port.h"
#include "bsp_board.h"
#include "bsp_lcd.h"
#include "bsp_sdram.h"
#include "w25qxx.h"

static app_t s_app;
static w25qxx_t s_flash_dev;
static flash_if_t s_flash;

static void boot_msg(const char *text)
{
    board_console_write((const uint8_t *)text, (uint16_t)strlen(text));
}

static void gps_sink(const uint8_t *data, uint16_t len, void *ctx)
{
    (void)ctx;
    app_feed_gps(&s_app, data, len, HAL_GetTick());
}

static void pc_sink(const uint8_t *data, uint16_t len, void *ctx)
{
    (void)ctx;
    app_feed_pc(&s_app, data, len, HAL_GetTick());
}

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
        HAL_GPIO_TogglePin(LED_PORT, LED_PIN);
        HAL_Delay(100U);
    }
}

int main(void)
{
    uint32_t led_ms = 0U;
    bool have_flash;
    char line[56];

    HAL_Init();
    board_init();
    boot_msg("[3] boot\r\n");

#if (BOARD_LCD_ENABLE != 0)
    if (!sdram_init()) {
        boot_msg("sdram init failed\r\n");
    } else if (!sdram_selftest(1024U * 1024U)) {
        boot_msg("sdram selftest failed\r\n");
    } else if (!lcd_init()) {
        boot_msg("lcd init failed\r\n");
    } else {
        board_set_lcd_ready(true);
        boot_msg("[4] lcd ready 800x480\r\n");
    }
#endif

    have_flash = w25qxx_init(&s_flash_dev, board_platform());
    w25qxx_bind(&s_flash_dev, &s_flash);
    (void)snprintf(line, sizeof(line), "[5] flash id=%06lX %s\r\n",
                   (unsigned long)s_flash_dev.jedec_id, have_flash ? "ok" : "FAIL");
    boot_msg(line);

    app_init(&s_app, board_platform(), have_flash ? &s_flash : NULL);
    boot_msg("[6] app ready\r\n");
#if (GPS_DEBUG != 0)
    boot_msg("[gpsdbg] enabled\r\n");
#endif
    boot_msg("\r\nBikeComputer V1.0 ready\r\n");
    if (!have_flash) {
        boot_msg("W25Q256 not detected: fault mode\r\n");
    }

    board_set_gps_sink(gps_sink, NULL);
    board_set_pc_sink(pc_sink, NULL);

    for (;;) {
        board_gps_pump();
        board_pc_pump();
        app_poll(&s_app, HAL_GetTick());

        if ((uint32_t)(HAL_GetTick() - led_ms) >= 500U) {
            led_ms = HAL_GetTick();
            HAL_GPIO_TogglePin(LED_PORT, LED_PIN);
        }
    }
}
