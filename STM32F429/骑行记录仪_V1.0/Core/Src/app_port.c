#include "app_port.h"

#include <stdio.h>
#include <string.h>

#include "bsp_board.h"
#include "bsp_lcd.h"
#include "stm32f4xx_hal_adc_ex.h"
#include "util_time.h"

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart3;
I2C_HandleTypeDef hi2c1;
SPI_HandleTypeDef hspi5;
ADC_HandleTypeDef hadc1;
RTC_HandleTypeDef hrtc;
DMA_HandleTypeDef hdma_usart3_rx;

#define GPS_RING_SIZE 1024U
#define PC_RING_SIZE 512U

static uint8_t s_gps_ring[GPS_RING_SIZE];
static volatile uint16_t s_gps_head;
static volatile uint16_t s_gps_tail;
static uint8_t s_gnss_dma[128];

static uint8_t s_pc_ring[PC_RING_SIZE];
static volatile uint16_t s_pc_head;
static volatile uint16_t s_pc_tail;
static uint8_t s_pc_byte;

static void (*s_gps_sink)(const uint8_t *data, uint16_t len, void *ctx);
static void *s_gps_ctx;
static void (*s_pc_sink)(const uint8_t *data, uint16_t len, void *ctx);
static void *s_pc_ctx;

static uint32_t s_rtc_ok;
static bool s_lcd_ready;

/* ------------------------------------------------------------------------- */
/* ring helpers (single producer ISR, single consumer main loop)             */
/* ------------------------------------------------------------------------- */

static void gps_ring_push(const uint8_t *data, uint16_t len)
{
    uint16_t i;

    for (i = 0U; i < len; i++) {
        uint16_t next = (uint16_t)((s_gps_head + 1U) % GPS_RING_SIZE);

        if (next != s_gps_tail) {
            s_gps_ring[s_gps_head] = data[i];
            s_gps_head = next;
        }
    }
}

static uint16_t gps_ring_read(uint8_t *out, uint16_t max)
{
    uint16_t n = 0U;

    while ((s_gps_tail != s_gps_head) && (n < max)) {
        out[n++] = s_gps_ring[s_gps_tail];
        s_gps_tail = (uint16_t)((s_gps_tail + 1U) % GPS_RING_SIZE);
    }
    return n;
}

static void pc_ring_push_byte(uint8_t b)
{
    uint16_t next = (uint16_t)((s_pc_head + 1U) % PC_RING_SIZE);

    if (next != s_pc_tail) {
        s_pc_ring[s_pc_head] = b;
        s_pc_head = next;
    }
}

static uint16_t pc_ring_read(uint8_t *out, uint16_t max)
{
    uint16_t n = 0U;

    while ((s_pc_tail != s_pc_head) && (n < max)) {
        out[n++] = s_pc_ring[s_pc_tail];
        s_pc_tail = (uint16_t)((s_pc_tail + 1U) % PC_RING_SIZE);
    }
    return n;
}

/* ------------------------------------------------------------------------- */
/* clocks                                                                    */
/* ------------------------------------------------------------------------- */

static void clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    RCC_PeriphCLKInitTypeDef periph = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /* Main PLL: 25 MHz HSE / 25 * 360 / 2 = 180 MHz. */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 25U;
    osc.PLL.PLLN = 360U;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = 7U;
    (void)HAL_RCC_OscConfig(&osc);

    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4; /* 45 MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV2; /* 90 MHz, SPI5 and LTDC */
    (void)HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5);

    /* RTC clock: preferably LSE, fall back to LSI when the crystal is absent.
     * Only the RTC oscillator is touched here, so a missing LSE can never
     * leave the main PLL unconfigured. */
    osc = (RCC_OscInitTypeDef){0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_LSE;
    osc.LSEState = RCC_LSE_ON;
    if (HAL_RCC_OscConfig(&osc) == HAL_OK) {
        s_rtc_ok = 1U;
        periph.RTCClockSelection = RCC_RTCCLKSOURCE_LSE;
    } else {
        osc = (RCC_OscInitTypeDef){0};
        osc.OscillatorType = RCC_OSCILLATORTYPE_LSI;
        osc.LSIState = RCC_LSI_ON;
        (void)HAL_RCC_OscConfig(&osc);
        s_rtc_ok = 0U;
        periph.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
    }
    periph.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    (void)HAL_RCCEx_PeriphCLKConfig(&periph);
    __HAL_RCC_RTC_ENABLE();
}

/* ------------------------------------------------------------------------- */
/* GPIO                                                                      */
/* ------------------------------------------------------------------------- */

static void gpio_init(void)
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

    /* USART1 PA9 TX / PA10 RX */
    gpio.Pin = GPIO_PIN_9 | GPIO_PIN_10;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* USART3 PB10 TX / PB11 RX for the GNSS module */
    gpio.Pin = GPIO_PIN_10 | GPIO_PIN_11;
    gpio.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* I2C1 PB6 SCL / PB7 SDA */
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_AF_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Alternate = GPIO_AF4_I2C1;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* SPI5 PF7 SCK / PF8 MISO / PF9 MOSI, PF6 software CS */
    gpio.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF5_SPI5;
    HAL_GPIO_Init(GPIOF, &gpio);

    gpio.Pin = FLASH_CS_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(FLASH_CS_PORT, &gpio);
    HAL_GPIO_WritePin(FLASH_CS_PORT, FLASH_CS_PIN, GPIO_PIN_SET);

    /* EC11 A/B/SW with pull-ups */
    gpio.Pin = EC11_A_PIN | EC11_B_PIN | EC11_SW_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(EC11_A_PORT, &gpio);

    /* On-board keys KEY1 (PA0) and KEY2 (PC13), active low */
    gpio.Pin = KEY1_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(KEY1_PORT, &gpio);
    gpio.Pin = KEY2_PIN;
    HAL_GPIO_Init(KEY2_PORT, &gpio);

    /* DHT11 single wire: open drain style output, released high */
    gpio.Pin = DHT11_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT11_PORT, &gpio);
    HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_SET);

    /* status LED, buzzer, LCD backlight */
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = LED_PIN;
    HAL_GPIO_Init(LED_PORT, &gpio);
    gpio.Pin = BUZZER_PIN;
    HAL_GPIO_Init(BUZZER_PORT, &gpio);
    gpio.Pin = LCD_BL_PIN;
    HAL_GPIO_Init(LCD_BL_PORT, &gpio);
    HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LCD_BL_PORT, LCD_BL_PIN, GPIO_PIN_SET);

    /* photoresistor analog input PA4 (ADC1_IN4) */
    gpio.Pin = GPIO_PIN_4;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);
}

/* ------------------------------------------------------------------------- */
/* peripherals                                                               */
/* ------------------------------------------------------------------------- */

static void uart_init(void)
{
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();

    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200U;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&huart1);

    huart3.Instance = USART3;
    huart3.Init.BaudRate = 9600U; /* GNSS default, verify the module manual */
    huart3.Init.WordLength = UART_WORDLENGTH_8B;
    huart3.Init.StopBits = UART_STOPBITS_1;
    huart3.Init.Parity = UART_PARITY_NONE;
    huart3.Init.Mode = UART_MODE_TX_RX;
    huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart3.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&huart3);

    __HAL_RCC_DMA1_CLK_ENABLE();
    hdma_usart3_rx.Instance = DMA1_Stream1;
    hdma_usart3_rx.Init.Channel = DMA_CHANNEL_4;
    hdma_usart3_rx.Init.Direction = DMA_PERIPH_TO_MEMORY;
    hdma_usart3_rx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart3_rx.Init.MemInc = DMA_MINC_ENABLE;
    hdma_usart3_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart3_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart3_rx.Init.Mode = DMA_NORMAL;
    hdma_usart3_rx.Init.Priority = DMA_PRIORITY_HIGH;
    hdma_usart3_rx.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    (void)HAL_DMA_Init(&hdma_usart3_rx);
    __HAL_LINKDMA(&huart3, hdmarx, hdma_usart3_rx);

    HAL_NVIC_SetPriority(DMA1_Stream1_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(DMA1_Stream1_IRQn);
    HAL_NVIC_SetPriority(USART3_IRQn, 5U, 0U);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    HAL_NVIC_SetPriority(USART1_IRQn, 6U, 0U);
    HAL_NVIC_EnableIRQ(USART1_IRQn);

    (void)HAL_UARTEx_ReceiveToIdle_DMA(&huart3, s_gnss_dma, sizeof(s_gnss_dma));
    (void)HAL_UART_Receive_IT(&huart1, &s_pc_byte, 1U);
}

static void i2c_init(void)
{
    __HAL_RCC_I2C1_CLK_ENABLE();

    hi2c1.Instance = I2C1;
    hi2c1.Init.ClockSpeed = 400000U;
    hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1 = 0U;
    hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c1.Init.OwnAddress2 = 0U;
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    (void)HAL_I2C_Init(&hi2c1);
}

static void spi_init(void)
{
    __HAL_RCC_SPI5_CLK_ENABLE();

    hspi5.Instance = SPI5;
    hspi5.Init.Mode = SPI_MODE_MASTER;
    hspi5.Init.Direction = SPI_DIRECTION_2LINES;
    hspi5.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi5.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi5.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi5.Init.NSS = SPI_NSS_SOFT;
    hspi5.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8; /* 90/8 = 11.25 MHz */
    hspi5.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi5.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi5.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi5.Init.CRCPolynomial = 10U;
    (void)HAL_SPI_Init(&hspi5);
}

static void adc_init(void)
{
    ADC_ChannelConfTypeDef ch = {0};

    __HAL_RCC_ADC1_CLK_ENABLE();

    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode = DISABLE;
    hadc1.Init.ContinuousConvMode = DISABLE;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion = 1U;
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    (void)HAL_ADC_Init(&hadc1);

    ch.Channel = ADC_CHANNEL_4;
    ch.Rank = 1U;
    ch.SamplingTime = ADC_SAMPLETIME_84CYCLES;
    ch.Offset = 0U;
    (void)HAL_ADC_ConfigChannel(&hadc1, &ch);
}

static void rtc_init(void)
{
    hrtc.Instance = RTC;
    hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
    hrtc.Init.AsynchPrediv = 127U;
    hrtc.Init.SynchPrediv = 255U;
    hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
    hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
    hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
    if (HAL_RTC_Init(&hrtc) != HAL_OK) {
        s_rtc_ok = 0U;
        return;
    }
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) != 0xA5A5U) {
        RTC_TimeTypeDef t = {0};
        RTC_DateTypeDef d = {0};

        t.Hours = 0U;
        t.Minutes = 0U;
        t.Seconds = 0U;
        t.TimeFormat = RTC_HOURFORMAT12_AM;
        t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
        t.StoreOperation = RTC_STOREOPERATION_RESET;
        d.WeekDay = RTC_WEEKDAY_THURSDAY;
        d.Month = RTC_MONTH_JANUARY;
        d.Date = 1U;
        d.Year = 26U;
        (void)HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN);
        (void)HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN);
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, 0xA5A5U);
    }
    s_rtc_ok = 1U;
}

static void dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* ------------------------------------------------------------------------- */
/* platform implementation                                                   */
/* ------------------------------------------------------------------------- */

static uint32_t port_now_ms(void)
{
    return HAL_GetTick();
}

static void port_delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000U);

    while ((uint32_t)(DWT->CYCCNT - start) < ticks) {
    }
}

static void port_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

static void port_log(const char *text)
{
    size_t n = strlen(text);

    board_console_write((const uint8_t *)text, (uint16_t)n);
    board_console_write((const uint8_t *)"\r\n", 2U);
}

static bool port_i2c_write(uint8_t addr7, const uint8_t *data, uint16_t len, uint32_t timeout)
{
    return HAL_I2C_Master_Transmit(&hi2c1, (uint16_t)(addr7 << 1), (uint8_t *)data, len,
                                   timeout) == HAL_OK;
}

static bool port_i2c_read(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t len, uint32_t timeout)
{
    return HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT, data, len,
                            timeout) == HAL_OK;
}

static bool port_spi(const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    static uint8_t ff[64];
    uint16_t done = 0U;

    if (ff[0] != 0xFFU) {
        memset(ff, 0xFF, sizeof(ff));
    }
    while (done < len) {
        uint16_t chunk = (uint16_t)((len - done) > 64U ? 64U : (len - done));
        const uint8_t *t = (tx != NULL) ? &tx[done] : ff;

        if (rx == NULL) {
            if (HAL_SPI_Transmit(&hspi5, (uint8_t *)t, chunk, 100U) != HAL_OK) {
                return false;
            }
        } else if (tx == NULL) {
            if (HAL_SPI_Receive(&hspi5, &rx[done], chunk, 100U) != HAL_OK) {
                return false;
            }
        } else {
            /* HAL_SPI_TransmitReceive proved unreliable on this board/HAL
             * combination (JEDEC read returned 0); split into TX then RX,
             * which is also what the working low-level probe does. */
            if (HAL_SPI_Transmit(&hspi5, (uint8_t *)t, chunk, 100U) != HAL_OK) {
                return false;
            }
            if (HAL_SPI_Receive(&hspi5, &rx[done], chunk, 100U) != HAL_OK) {
                return false;
            }
        }
        done = (uint16_t)(done + chunk);
    }
    return true;
}

static bool port_adc(uint8_t channel, uint16_t *raw)
{
    ADC_ChannelConfTypeDef ch = {0};

    if (channel != 4U) {
        return false;
    }
    ch.Channel = ADC_CHANNEL_4;
    ch.Rank = 1U;
    ch.SamplingTime = ADC_SAMPLETIME_84CYCLES;
    ch.Offset = 0U;
    (void)HAL_ADC_ConfigChannel(&hadc1, &ch);
    if (HAL_ADC_Start(&hadc1) != HAL_OK) {
        return false;
    }
    if (HAL_ADC_PollForConversion(&hadc1, 5U) != HAL_OK) {
        (void)HAL_ADC_Stop(&hadc1);
        return false;
    }
    *raw = (uint16_t)HAL_ADC_GetValue(&hadc1);
    (void)HAL_ADC_Stop(&hadc1);
    return true;
}

static void port_gpio_write(bsp_pin_t pin, bool level)
{
    GPIO_PinState st = level ? GPIO_PIN_SET : GPIO_PIN_RESET;

    switch (pin) {
    case PIN_EC11_A:
    case PIN_EC11_B:
    case PIN_EC11_SW:
        break; /* inputs */
    case PIN_DHT11:
        HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, st);
        break;
    case PIN_LED_STATUS:
        HAL_GPIO_WritePin(LED_PORT, LED_PIN, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
        break;
    case PIN_BUZZER:
        HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, st);
        break;
    case PIN_LCD_BACKLIGHT:
        HAL_GPIO_WritePin(LCD_BL_PORT, LCD_BL_PIN, st);
        break;
    case PIN_FLASH_CS:
        HAL_GPIO_WritePin(FLASH_CS_PORT, FLASH_CS_PIN, st);
        break;
    default:
        break;
    }
}

static bool port_gpio_read(bsp_pin_t pin)
{
    switch (pin) {
    case PIN_EC11_A: return HAL_GPIO_ReadPin(EC11_A_PORT, EC11_A_PIN) == GPIO_PIN_SET;
    case PIN_EC11_B: return HAL_GPIO_ReadPin(EC11_B_PORT, EC11_B_PIN) == GPIO_PIN_SET;
    case PIN_EC11_SW: return HAL_GPIO_ReadPin(EC11_SW_PORT, EC11_SW_PIN) == GPIO_PIN_SET;
    case PIN_DHT11: return HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) == GPIO_PIN_SET;
    case PIN_KEY1: return HAL_GPIO_ReadPin(KEY1_PORT, KEY1_PIN) == GPIO_PIN_SET;
    case PIN_KEY2: return HAL_GPIO_ReadPin(KEY2_PORT, KEY2_PIN) == GPIO_PIN_SET;
    default: return true;
    }
}

static uint32_t port_rtc_get(void)
{
    RTC_TimeTypeDef t;
    RTC_DateTypeDef d;
    utc_time_t u;

    if (s_rtc_ok == 0U) {
        return 0U;
    }
    if (HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN) != HAL_OK) {
        return 0U;
    }
    if (HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN) != HAL_OK) {
        return 0U;
    }
    u.year = (uint16_t)(2000U + d.Year);
    u.month = (uint8_t)d.Month;
    u.day = (uint8_t)d.Date;
    u.hour = (uint8_t)t.Hours;
    u.minute = (uint8_t)t.Minutes;
    u.second = (uint8_t)t.Seconds;
    return time_utc_to_epoch(&u);
}

static bool port_rtc_set(uint32_t epoch)
{
    utc_time_t u;
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};

    if (s_rtc_ok == 0U) {
        return false;
    }
    time_epoch_to_utc(epoch, &u);
    t.Hours = u.hour;
    t.Minutes = u.minute;
    t.Seconds = u.second;
    t.TimeFormat = RTC_HOURFORMAT12_AM;
    t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    t.StoreOperation = RTC_STOREOPERATION_RESET;
    d.Year = (uint8_t)(u.year % 100U);
    d.Month = (uint8_t)u.month;
    d.Date = (uint8_t)u.day;
    d.WeekDay = RTC_WEEKDAY_MONDAY;
    if (HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN) != HAL_OK) {
        return false;
    }
    return HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN) == HAL_OK;
}

static uint16_t *port_fb(void)
{
#if (BOARD_LCD_ENABLE != 0)
    return s_lcd_ready ? lcd_draw_buffer() : NULL;
#else
    (void)s_lcd_ready;
    return NULL;
#endif
}

static void port_present(void)
{
#if (BOARD_LCD_ENABLE != 0)
    if (s_lcd_ready) {
        lcd_present();
    }
#endif
}

static void port_lock(void)
{
    __disable_irq();
}

static void port_unlock(void)
{
    __enable_irq();
}

static const platform_t s_platform = {
    port_now_ms, port_delay_us, port_delay_ms, board_console_write, port_log,
    port_i2c_write, port_i2c_read, port_spi, port_adc,
    port_gpio_write, port_gpio_read, port_rtc_get, port_rtc_set,
    port_fb, port_present, port_lock, port_unlock
};

const platform_t *board_platform(void)
{
    return &s_platform;
}

void board_console_write(const uint8_t *data, uint16_t len)
{
    if ((data == NULL) || (len == 0U)) {
        return;
    }
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)data, len, 100U);
}

void board_spi_flash_probe(uint8_t id[3], int *tx_status, int *rx_status)
{
    uint8_t cmd = 0x9FU;

    id[0] = 0U;
    id[1] = 0U;
    id[2] = 0U;
    HAL_GPIO_WritePin(FLASH_CS_PORT, FLASH_CS_PIN, GPIO_PIN_RESET);
    HAL_Delay(2U);
    *tx_status = (int)HAL_SPI_Transmit(&hspi5, &cmd, 1U, 100U);
    *rx_status = (int)HAL_SPI_Receive(&hspi5, id, 3U, 100U);
    HAL_GPIO_WritePin(FLASH_CS_PORT, FLASH_CS_PIN, GPIO_PIN_SET);
}

bool board_i2c_probe(uint8_t addr7)
{
    return HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr7 << 1), 3U, 20U) == HAL_OK;
}

void board_set_lcd_ready(bool ready)
{
    s_lcd_ready = ready;
}

void board_led(bool on)
{
    HAL_GPIO_WritePin(LED_PORT, LED_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void board_beep(uint16_t ms)
{
    HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_SET);
    HAL_Delay(ms);
    HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_RESET);
}

static void console_str(const char *text)
{
    board_console_write((const uint8_t *)text, (uint16_t)strlen(text));
}

void board_init(void)
{
    clock_config();
    gpio_init();
    dwt_init();
    uart_init();
    console_str("\r\n[1] uart 115200 ok\r\n");
    i2c_init();
    spi_init();
    adc_init();
    rtc_init();
    console_str("[2] periph init done\r\n");
}

void board_set_gps_sink(void (*sink)(const uint8_t *, uint16_t, void *), void *ctx)
{
    s_gps_sink = sink;
    s_gps_ctx = ctx;
}

void board_set_pc_sink(void (*sink)(const uint8_t *, uint16_t, void *), void *ctx)
{
    s_pc_sink = sink;
    s_pc_ctx = ctx;
}

void board_gps_pump(void)
{
    uint8_t chunk[64];
    uint16_t n = gps_ring_read(chunk, sizeof(chunk));

    if ((n > 0U) && (s_gps_sink != NULL)) {
        s_gps_sink(chunk, n, s_gps_ctx);
    }
}

void board_pc_pump(void)
{
    uint8_t chunk[64];
    uint16_t n = pc_ring_read(chunk, sizeof(chunk));

    if ((n > 0U) && (s_pc_sink != NULL)) {
        s_pc_sink(chunk, n, s_pc_ctx);
    }
}

/* Called from the HAL callbacks in stm32f4xx_it.c. */
void board_on_gnss_dma(const uint8_t *data, uint16_t len)
{
    gps_ring_push(data, len);
}

void board_on_pc_byte(void)
{
    pc_ring_push_byte(s_pc_byte);
    (void)HAL_UART_Receive_IT(&huart1, &s_pc_byte, 1U);
}

/* ------------------------------------------------------------------------- */
/* HAL callbacks                                                             */
/* ------------------------------------------------------------------------- */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        board_on_pc_byte();
    }
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart->Instance == USART3) {
        board_on_gnss_dma(s_gnss_dma, Size);
        (void)HAL_UARTEx_ReceiveToIdle_DMA(&huart3, s_gnss_dma, sizeof(s_gnss_dma));
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        (void)HAL_UART_Receive_IT(&huart1, &s_pc_byte, 1U);
    } else if (huart->Instance == USART3) {
        (void)HAL_UARTEx_ReceiveToIdle_DMA(&huart3, s_gnss_dma, sizeof(s_gnss_dma));
    }
}
