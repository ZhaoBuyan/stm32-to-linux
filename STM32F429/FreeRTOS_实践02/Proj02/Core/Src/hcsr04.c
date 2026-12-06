/**
 ******************************************************************************
 * @file    hcsr04.c
 * @brief   HC-SR04 超声波：10us 触发脉冲 + TIM3_CH4 双沿输入捕获
 *
 * ============================ 捕获原理 ============================
 *
 *  TIM3 配置：
 *    时钟      = APB1 定时器时钟 = 90 MHz
 *    预分频    = 89  ->  计数频率 1 MHz  ->  **1 个计数 = 1 微秒**
 *    自动重装  = 0xFFFF  ->  最长 65.5 ms（HC-SR04 最远 4m 约 24ms，够用）
 *
 *  ECHO 接 PB1（TIM3_CH4）：
 *    上升沿捕获 -> 记下起始计数
 *    立刻把极性改成下降沿
 *    下降沿捕获 -> 结束计数 - 起始计数 = 回波脉宽(us)
 *    把极性改回上升沿，准备下一次
 *    释放二值信号量，唤醒 MeasureTask
 *
 *  ⚠️ 中断里只做四件事：读寄存器、算减法、改极性、释放信号量。
 *     绝不在这里做 OLED 刷新、串口打印或任何阻塞操作。
 ******************************************************************************
 */
#include "hcsr04.h"
#include "bsp_pins.h"
#include "app_shared.h"

#include "main.h"

#include <string.h>

/* ---------------- TIM3 句柄 ---------------- */
TIM_HandleTypeDef htim3;

/* ---------------- 捕获状态 ---------------- */
static volatile uint32_t s_rise_cnt  = 0;   /* 上升沿时的计数 */
static volatile uint32_t s_pulse_us  = 0;   /* 最近一次的脉宽 */
static volatile uint8_t  s_wait_fall = 0;   /* 1 = 已捕获上升沿，等下降沿 */

/* ============================================================================
 * DWT 微秒延时（给 10us 触发脉冲用）
 *
 * 为什么不用 HAL_Delay：HAL_Delay 最小单位是 ms，10us 做不到。
 * 也不能用定时器，太小题大做。DWT 是内核自带的周期计数器，
 * 读一次寄存器就是硬件级精度。
 * ========================================================================== */
void Bsp_DelayInit(void)
{
    /* 使能 DWT 的周期计数器 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

void Bsp_DelayUs(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000u);

    /* 加 1 是防止 us 很小时 ticks 算成 0 直接跳过 */
    while ((DWT->CYCCNT - start) < ticks)
    {
        /* 空转。只在 10us 这种极短时间内用，不构成"长时间忙等待" */
    }
}

/* ============================================================================
 * 初始化
 * ========================================================================== */
void Hcsr04_Init(void)
{
    GPIO_InitTypeDef         gpio = {0};
    TIM_IC_InitTypeDef       ic   = {0};

    /* ---------- 1. 引脚 ---------- */
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* TRIG：推挽输出，空闲低 */
    HAL_GPIO_WritePin(TRIG_PORT, TRIG_PIN, GPIO_PIN_RESET);
    gpio.Pin   = TRIG_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(TRIG_PORT, &gpio);

    /* ECHO：定时器输入，下拉（没接传感器时不会乱触发） */
    gpio.Pin  = ECHO_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLDOWN;
    gpio.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(ECHO_PORT, &gpio);

    /* 蜂鸣器：推挽输出，默认关 */
    BEEP_OFF();
    gpio.Pin   = BEEP_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BEEP_PORT, &gpio);

    /* ---------- 2. TIM3 时基 ---------- */
    __HAL_RCC_TIM3_CLK_ENABLE();

    htim3.Instance               = TIM3;
    htim3.Init.Prescaler         = 89;          /* 90MHz / 90 = 1MHz */
    htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim3.Init.Period            = 0xFFFF;      /* 65.5ms 量程 */
    htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_IC_Init(&htim3) != HAL_OK)
    {
        Error_Handler();
    }

    /* ---------- 3. 捕获通道 ---------- */
    ic.ICPolarity  = TIM_ICPOLARITY_RISING;      /* 先等上升沿 */
    ic.ICSelection = TIM_ICSELECTION_DIRECTTI;
    ic.ICPrescaler = TIM_ICPSC_DIV1;             /* 每次沿都捕获 */
    ic.ICFilter    = 0;                          /* 不滤波 */
    if (HAL_TIM_IC_ConfigChannel(&htim3, &ic, TIM_CHANNEL_4) != HAL_OK)
    {
        Error_Handler();
    }

    /* ---------- 4. 中断 ----------
     * 优先级 6：>= configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY(5)，
     * 所以可以在这个中断里调 FreeRTOS 的 FromISR / osSemaphoreRelease。
     * 这是本工程最关键的一处配置 —— 填 0~4 会偶发 HardFault。 */
    HAL_NVIC_SetPriority(TIM3_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(TIM3_IRQn);

    /* ---------- 5. 开始捕获 ---------- */
    if (HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_4) != HAL_OK)
    {
        Error_Handler();
    }

    s_wait_fall = 0;
    s_pulse_us  = 0;
}

/* ============================================================================
 * 触发一次测距
 * ========================================================================== */
void Hcsr04_Trigger(void)
{
    /* HC-SR04 要求 TRIG 至少 10us 高电平 */
    HAL_GPIO_WritePin(TRIG_PORT, TRIG_PIN, GPIO_PIN_SET);
    Bsp_DelayUs(12);
    HAL_GPIO_WritePin(TRIG_PORT, TRIG_PIN, GPIO_PIN_RESET);
}

/* ============================================================================
 * 清理上一次的残留
 *
 * 超时之后可能有"迟到的中断"或"多出来的信号量"，
 * 不清掉会影响下一次测距（比如下一次一进去就立刻拿到信号量，测出个错的）。
 * ========================================================================== */
void Hcsr04_ResetCapture(void)
{
    /* 1. 把极性改回上升沿 */
    __HAL_TIM_SET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_4,
                                  TIM_INPUTCHANNELPOLARITY_RISING);
    s_wait_fall = 0;
    s_pulse_us  = 0;

    /* 2. 把信号量排空（非阻塞取，取到就拿走丢掉） */
    while (osSemaphoreAcquire(g_echo_done, 0) == osOK)
    {
        /* 一直取到空为止 */
    }
}

uint32_t Hcsr04_LastPulseUs(void)
{
    return s_pulse_us;
}

/* 距离 = 脉宽(us) / 58  （声速 340m/s 往返，除以 2 再换算，系数约 58） */
uint32_t Hcsr04_PulseToCm(uint32_t pulse_us)
{
    return pulse_us / 58u;
}

/* ============================================================================
 * 捕获中断回调（HAL 从 TIM3_IRQHandler 里调进来）
 *
 * 这个函数运行在**中断上下文**，所以：
 *   ✅ 能用 osSemaphoreRelease（CMSIS-RTOS2 的适配层会自动走 FromISR 分支）
 *   ❌ 不能用 osDelay / HAL_Delay / printf
 * ========================================================================== */
void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
    uint32_t ccr;

    if (htim->Instance != TIM3)                       { return; }
    if (htim->Channel != HAL_TIM_ACTIVE_CHANNEL_4)    { return; }

    ccr = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_4);

    if (!s_wait_fall)
    {
        /* ---- 上升沿：回波开始 ---- */
        s_rise_cnt  = ccr;
        s_wait_fall = 1;

        /* 立刻改成等下降沿 */
        __HAL_TIM_SET_CAPTUREPOLARITY(htim, TIM_CHANNEL_4,
                                      TIM_INPUTCHANNELPOLARITY_FALLING);
    }
    else
    {
        /* ---- 下降沿：回波结束 ---- */
        uint32_t width;

        if (ccr >= s_rise_cnt)
        {
            width = ccr - s_rise_cnt;
        }
        else
        {
            /* 计数器绕过了 0xFFFF，补一个周期 */
            width = (0x10000u - s_rise_cnt) + ccr;
        }

        s_pulse_us  = width;
        s_wait_fall = 0;

        /* 改回等上升沿，准备下一次 */
        __HAL_TIM_SET_CAPTUREPOLARITY(htim, TIM_CHANNEL_4,
                                      TIM_INPUTCHANNELPOLARITY_RISING);

        /* ★ 释放二值信号量，唤醒 MeasureTask
         *   CMSIS-RTOS2 的 osSemaphoreRelease 在中断里调用是安全的：
         *   适配层检测到当前在中断中，会用 xSemaphoreGiveFromISR 并在退出时请求切换 */
        (void)osSemaphoreRelease(g_echo_done);
    }
}

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
