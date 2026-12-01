#include "bsp_sdram.h"

#include <string.h>

#include "bsp_board.h"

#define SDRAM_REFRESH_COUNT 683U

SDRAM_HandleTypeDef hsdram1;
static FMC_SDRAM_CommandTypeDef s_cmd;

/* Pin groups verified against the core-board schematic B2B map. */
static void fmc_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();

    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_FMC;

    /* Address A0..A5 = PF0..PF5, A6..A9 = PF12..PF15, A10..A12 = PG0..PG2 */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5 |
               GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOF, &gpio);
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2;
    HAL_GPIO_Init(GPIOG, &gpio);

    /* Data D0..D15 */
    gpio.Pin = GPIO_PIN_14 | GPIO_PIN_15 | GPIO_PIN_0 | GPIO_PIN_1;
    HAL_GPIO_Init(GPIOD, &gpio);
    gpio.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12 |
               GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOE, &gpio);
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* Control: RAS PF11, CAS PG15, CLK PG8, BA0/BA1 PG4/PG5,
     * NWE PC0, CS PH6, CKE PH7, NBL0/NBL1 PE0/PE1 */
    gpio.Pin = GPIO_PIN_11;
    HAL_GPIO_Init(GPIOF, &gpio);
    gpio.Pin = GPIO_PIN_8 | GPIO_PIN_15 | GPIO_PIN_4 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOG, &gpio);
    gpio.Pin = GPIO_PIN_0;
    HAL_GPIO_Init(GPIOC, &gpio);
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOH, &gpio);
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
    HAL_GPIO_Init(GPIOE, &gpio);
}

static void sdram_sequence(void)
{
    uint32_t mode;

    s_cmd.CommandMode = FMC_SDRAM_CMD_CLK_ENABLE;
    s_cmd.CommandTarget = FMC_SDRAM_CMD_TARGET_BANK2;
    s_cmd.AutoRefreshNumber = 1U;
    s_cmd.ModeRegisterDefinition = 0U;
    (void)HAL_SDRAM_SendCommand(&hsdram1, &s_cmd, 0x1000U);
    HAL_Delay(1U);

    s_cmd.CommandMode = FMC_SDRAM_CMD_PALL;
    (void)HAL_SDRAM_SendCommand(&hsdram1, &s_cmd, 0x1000U);

    s_cmd.CommandMode = FMC_SDRAM_CMD_AUTOREFRESH_MODE;
    s_cmd.AutoRefreshNumber = 8U;
    (void)HAL_SDRAM_SendCommand(&hsdram1, &s_cmd, 0x1000U);

    /* BL=4, sequential, CL=2, standard, single write */
    mode = 0x00000222U;
    s_cmd.CommandMode = FMC_SDRAM_CMD_LOAD_MODE;
    s_cmd.AutoRefreshNumber = 1U;
    s_cmd.ModeRegisterDefinition = mode;
    (void)HAL_SDRAM_SendCommand(&hsdram1, &s_cmd, 0x1000U);

    (void)HAL_SDRAM_ProgramRefreshRate(&hsdram1, SDRAM_REFRESH_COUNT);
}

bool sdram_init(void)
{
    FMC_SDRAM_TimingTypeDef timing = {0};

    fmc_gpio_init();
    __HAL_RCC_FMC_CLK_ENABLE();

    hsdram1.Instance = FMC_SDRAM_DEVICE;
    hsdram1.Init.SDBank = FMC_SDRAM_BANK2;
    hsdram1.Init.ColumnBitsNumber = FMC_SDRAM_COLUMN_BITS_NUM_9;
    hsdram1.Init.RowBitsNumber = FMC_SDRAM_ROW_BITS_NUM_13;
    hsdram1.Init.MemoryDataWidth = FMC_SDRAM_MEM_BUS_WIDTH_16;
    hsdram1.Init.InternalBankNumber = FMC_SDRAM_INTERN_BANKS_NUM_4;
    hsdram1.Init.CASLatency = FMC_SDRAM_CAS_LATENCY_2;
    hsdram1.Init.WriteProtection = FMC_SDRAM_WRITE_PROTECTION_DISABLE;
    hsdram1.Init.SDClockPeriod = FMC_SDRAM_CLOCK_PERIOD_2;
    hsdram1.Init.ReadBurst = FMC_SDRAM_RBURST_ENABLE;
    hsdram1.Init.ReadPipeDelay = FMC_SDRAM_RPIPE_DELAY_1;

    timing.LoadToActiveDelay = 2U;
    timing.ExitSelfRefreshDelay = 7U;
    timing.SelfRefreshTime = 4U;
    timing.RowCycleDelay = 7U;
    timing.WriteRecoveryTime = 2U;
    timing.RPDelay = 2U;
    timing.RCDDelay = 2U;

    if (HAL_SDRAM_Init(&hsdram1, &timing) != HAL_OK) {
        return false;
    }
    sdram_sequence();
    return true;
}

bool sdram_selftest(uint32_t bytes)
{
    volatile uint16_t *p = (volatile uint16_t *)SDRAM_BASE_ADDR;
    uint32_t words = bytes / 2U;
    uint32_t i;

    if ((bytes == 0U) || (bytes > SDRAM_SIZE_BYTES)) {
        return false;
    }
    for (i = 0U; i < words; i++) {
        p[i] = (uint16_t)(0xA5A5U ^ (uint16_t)(i * 7U));
    }
    for (i = 0U; i < words; i++) {
        if (p[i] != (uint16_t)(0xA5A5U ^ (uint16_t)(i * 7U))) {
            return false;
        }
    }
    return true;
}
