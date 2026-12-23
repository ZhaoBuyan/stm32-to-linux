/**
 ******************************************************************************
 * @file    adc_pot.c
 * @brief   通道 A：板载电位器 PC3 -> ADC1_IN13
 *
 * 为什么单次轮询就够：
 *   采集任务 200ms 才读一次，一次转换在 22.5MHz ADC 时钟下（480+12 周期）
 *   约 22us。用 HAL_ADC_Start + PollForConversion 阻塞 22us 完全可接受，
 *   不会影响 200ms 的采集周期。不用 DMA 是为了少一个依赖。
 ******************************************************************************
 */
#include "adc_pot.h"
#include "bsp_pins.h"

#include "main.h"

static ADC_HandleTypeDef hadc1;

void Pot_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    /* PC3：模拟输入模式 */
    __HAL_RCC_GPIOC_CLK_ENABLE();
    gpio.Pin  = GPIO_PIN_3;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* ADC 时钟：PCLK2 90MHz / 4 = 22.5MHz（≤36MHz）*/
    __HAL_RCC_ADC1_CLK_ENABLE();
    ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE) | ADC_CCR_ADCPRE_0;   /* DIV4 */

    hadc1.Instance                   = ADC1;
    hadc1.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;
    hadc1.Init.Resolution            = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode          = DISABLE;
    hadc1.Init.ContinuousConvMode    = DISABLE;        /* 单次转换 */
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion       = 1;
    hadc1.Init.DMAContinuousRequests = DISABLE;
    hadc1.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
    if (HAL_ADC_Init(&hadc1) != HAL_OK)
    {
        Error_Handler();
    }

    {
        ADC_ChannelConfTypeDef ch = {0};

        ch.Channel      = POT_ADC_CHANNEL;
        ch.Rank         = 1;
        ch.SamplingTime = ADC_SAMPLETIME_480CYCLES;
        ch.Offset       = 0;
        if (HAL_ADC_ConfigChannel(&hadc1, &ch) != HAL_OK)
        {
            Error_Handler();
        }
    }

    /* 第一次转换丢弃（让 ADC 稳定） */
    (void)HAL_ADC_Start(&hadc1);
    (void)HAL_ADC_PollForConversion(&hadc1, 10);
    (void)HAL_ADC_GetValue(&hadc1);
}

uint16_t Pot_ReadRaw(void)
{
    uint16_t v = 0;

    if (HAL_ADC_Start(&hadc1) != HAL_OK)
    {
        return 0xFFFFu;
    }
    if (HAL_ADC_PollForConversion(&hadc1, 10u) != HAL_OK)
    {
        HAL_ADC_Stop(&hadc1);
        return 0xFFFFu;
    }
    v = (uint16_t)HAL_ADC_GetValue(&hadc1);
    HAL_ADC_Stop(&hadc1);

    return v;
}
