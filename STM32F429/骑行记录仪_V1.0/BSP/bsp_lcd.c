#include "bsp_lcd.h"

#include "bsp_board.h"

LTDC_HandleTypeDef hltdc;
static LTDC_LayerCfgTypeDef s_layer;
static uint16_t *s_draw;

static void lcd_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t af)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin = pin;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = af;
    HAL_GPIO_Init(port, &gpio);
}

static void lcd_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();

    /* Red */
    lcd_pin(GPIOH, GPIO_PIN_2, GPIO_AF14_LTDC);  /* R0 */
    lcd_pin(GPIOH, GPIO_PIN_3, GPIO_AF14_LTDC);  /* R1 */
    lcd_pin(GPIOH, GPIO_PIN_8, GPIO_AF14_LTDC);  /* R2 */
    lcd_pin(GPIOB, GPIO_PIN_0, GPIO_AF9_LTDC);   /* R3 (PB0 uses AF9) */
    lcd_pin(GPIOA, GPIO_PIN_11, GPIO_AF14_LTDC); /* R4 */
    lcd_pin(GPIOA, GPIO_PIN_12, GPIO_AF14_LTDC); /* R5 */
    lcd_pin(GPIOB, GPIO_PIN_1, GPIO_AF9_LTDC);   /* R6 (PB1 uses AF9) */
    lcd_pin(GPIOG, GPIO_PIN_6, GPIO_AF14_LTDC);  /* R7 */

    /* Green */
    lcd_pin(GPIOE, GPIO_PIN_5, GPIO_AF14_LTDC);  /* G0 */
    lcd_pin(GPIOE, GPIO_PIN_6, GPIO_AF14_LTDC);  /* G1 */
    lcd_pin(GPIOH, GPIO_PIN_13, GPIO_AF14_LTDC); /* G2 */
    lcd_pin(GPIOG, GPIO_PIN_10, GPIO_AF9_LTDC);  /* G3 (PG10 uses AF9) */
    lcd_pin(GPIOH, GPIO_PIN_15, GPIO_AF14_LTDC); /* G4 */
    lcd_pin(GPIOI, GPIO_PIN_0, GPIO_AF14_LTDC);  /* G5 */
    lcd_pin(GPIOC, GPIO_PIN_7, GPIO_AF14_LTDC);  /* G6 */
    lcd_pin(GPIOI, GPIO_PIN_2, GPIO_AF14_LTDC);  /* G7 */

    /* Blue */
    lcd_pin(GPIOE, GPIO_PIN_4, GPIO_AF14_LTDC);  /* B0 */
    lcd_pin(GPIOG, GPIO_PIN_12, GPIO_AF14_LTDC); /* B1 */
    lcd_pin(GPIOD, GPIO_PIN_6, GPIO_AF14_LTDC);  /* B2 */
    lcd_pin(GPIOG, GPIO_PIN_11, GPIO_AF14_LTDC); /* B3 */
    lcd_pin(GPIOI, GPIO_PIN_4, GPIO_AF14_LTDC);  /* B4 */
    lcd_pin(GPIOA, GPIO_PIN_3, GPIO_AF14_LTDC);  /* B5 */
    lcd_pin(GPIOB, GPIO_PIN_8, GPIO_AF14_LTDC);  /* B6 */
    lcd_pin(GPIOB, GPIO_PIN_9, GPIO_AF14_LTDC);  /* B7 */

    /* Timing */
    lcd_pin(GPIOG, GPIO_PIN_7, GPIO_AF14_LTDC);  /* CLK */
    lcd_pin(GPIOI, GPIO_PIN_10, GPIO_AF14_LTDC); /* HSYNC */
    lcd_pin(GPIOI, GPIO_PIN_9, GPIO_AF14_LTDC);  /* VSYNC */
    lcd_pin(GPIOF, GPIO_PIN_10, GPIO_AF14_LTDC); /* DE */

    /* Panel control: DISP (PD4) and backlight (PD7) as push-pull outputs. */
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = LCD_DISP_PIN | LCD_BL_PIN;
    HAL_GPIO_Init(GPIOD, &gpio);
    HAL_GPIO_WritePin(LCD_DISP_PORT, LCD_DISP_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(LCD_BL_PORT, LCD_BL_PIN, GPIO_PIN_RESET);
}

static bool lcd_clock_init(void)
{
    RCC_PeriphCLKInitTypeDef periph = {0};

    /* VCO input = HSE / PLLM = 1 MHz; 400 / 6 / 2 = 33.33 MHz pixel clock.
     * PLLSAI must be configured through PeriphCLKConfig: HAL first disables
     * PLLSAI there, so a separate EnablePLLSAI() call would be overwritten. */
    periph.PeriphClockSelection = RCC_PERIPHCLK_LTDC;
    periph.PLLSAI.PLLSAIN = 400U;
    periph.PLLSAI.PLLSAIQ = 7U;
    periph.PLLSAI.PLLSAIR = 6U;
    periph.PLLSAIDivR = RCC_PLLSAIDIVR_2;
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
        return false;
    }
    __HAL_RCC_LTDC_CLK_ENABLE();
    return true;
}

bool lcd_init(void)
{
    if (!lcd_clock_init()) {
        return false;
    }
    lcd_gpio_init();

    hltdc.Instance = LTDC;
    hltdc.Init.HSPolarity = LTDC_HSPOLARITY_AL;
    hltdc.Init.VSPolarity = LTDC_VSPOLARITY_AL;
    hltdc.Init.DEPolarity = LTDC_DEPOLARITY_AL;
    hltdc.Init.PCPolarity = LTDC_PCPOLARITY_IPC;
    hltdc.Init.HorizontalSync = LCD_HSW - 1U;
    hltdc.Init.VerticalSync = LCD_VSW - 1U;
    hltdc.Init.AccumulatedHBP = LCD_HSW + LCD_HBP - 1U;
    hltdc.Init.AccumulatedVBP = LCD_VSW + LCD_VBP - 1U;
    hltdc.Init.AccumulatedActiveW = LCD_HSW + LCD_HBP + LCD_WIDTH - 1U;
    hltdc.Init.AccumulatedActiveH = LCD_VSW + LCD_VBP + LCD_HEIGHT - 1U;
    hltdc.Init.TotalWidth = LCD_HSW + LCD_HBP + LCD_WIDTH + LCD_HFP - 1U;
    hltdc.Init.TotalHeigh = LCD_VSW + LCD_VBP + LCD_HEIGHT + LCD_VFP - 1U;
    hltdc.Init.Backcolor.Blue = 0U;
    hltdc.Init.Backcolor.Green = 0U;
    hltdc.Init.Backcolor.Red = 0U;
    if (HAL_LTDC_Init(&hltdc) != HAL_OK) {
        return false;
    }

    s_layer.WindowX0 = 0U;
    s_layer.WindowX1 = LCD_WIDTH;
    s_layer.WindowY0 = 0U;
    s_layer.WindowY1 = LCD_HEIGHT;
    s_layer.PixelFormat = LTDC_PIXEL_FORMAT_RGB565;
    s_layer.Alpha = 255U;
    s_layer.Alpha0 = 0U;
    s_layer.BlendingFactor1 = LTDC_BLENDING_FACTOR1_CA;
    s_layer.BlendingFactor2 = LTDC_BLENDING_FACTOR2_CA;
    s_layer.FBStartAdress = LCD_FRAMEBUFFER_ADDR;
    s_layer.ImageWidth = LCD_WIDTH;
    s_layer.ImageHeight = LCD_HEIGHT;
    s_layer.Backcolor.Blue = 0U;
    s_layer.Backcolor.Green = 0U;
    s_layer.Backcolor.Red = 0U;
    if (HAL_LTDC_ConfigLayer(&hltdc, &s_layer, 0U) != HAL_OK) {
        return false;
    }

    /* Clear both buffers before enabling the panel, then backlight on. */
    {
        uint16_t *fb0 = (uint16_t *)LCD_FB0_ADDR;
        uint16_t *fb1 = (uint16_t *)LCD_FB1_ADDR;
        uint32_t i;

        for (i = 0U; i < (LCD_WIDTH * LCD_HEIGHT); i++) {
            fb0[i] = 0x0000U;
            fb1[i] = 0x0000U;
        }
#if (LCD_BOOT_TEST != 0)
        for (i = 0U; i < (LCD_WIDTH * LCD_HEIGHT); i++) {
            uint32_t row = i / LCD_WIDTH;

            fb0[i] = (row < 160U) ? 0xF800U : ((row < 320U) ? 0x07E0U : 0x001FU);
            fb1[i] = fb0[i];
        }
        HAL_Delay(1500U);
#endif
    }
    s_draw = (uint16_t *)LCD_FB0_ADDR;
    HAL_GPIO_WritePin(LCD_BL_PORT, LCD_BL_PIN, GPIO_PIN_SET);
    return true;
}

uint16_t *lcd_draw_buffer(void)
{
    return s_draw;
}

void lcd_present(void)
{
    /* Switch the LTDC layer address at the next vertical blanking to avoid
     * tearing: the panel keeps scanning the finished buffer while the next
     * frame is drawn into the other one. */
    (void)HAL_LTDC_SetAddress_NoReload(&hltdc, (uint32_t)s_draw, 0U);
    (void)HAL_LTDC_Reload(&hltdc, LTDC_RELOAD_VERTICAL_BLANKING);
    s_draw = (s_draw == (uint16_t *)LCD_FB0_ADDR) ? (uint16_t *)LCD_FB1_ADDR
                                                  : (uint16_t *)LCD_FB0_ADDR;
}

void lcd_backlight(bool on)
{
    HAL_GPIO_WritePin(LCD_BL_PORT, LCD_BL_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
