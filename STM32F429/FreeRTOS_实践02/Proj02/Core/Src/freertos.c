/**
 ******************************************************************************
 * @file    freertos.c
 * @brief   应用层：3 个任务 + 同步对象 + 报警状态机
 *
 * ============================ 任务划分 ============================
 *
 *  任务            优先级          周期        职责
 *  ─────────────────────────────────────────────────────────────────────
 *  MeasureTask     AboveNormal(32) 200 ms      触发测距、等信号量、算距离
 *  ApplicationTask Normal(24)      100 ms      显示、报警、按键、串口
 *  HeartbeatTask   Low(8)          100 ms      心跳灯，证明调度器活着
 *
 * 为什么 MeasureTask 优先级最高：
 *   它每 200ms 只有一次很短的工作（触发 + 等），等的时候**阻塞**，
 *   不占 CPU。给高优先级是为了它被信号量唤醒后能立刻算出结果，
 *   不让显示/串口把它拖到测距窗口之外。
 *
 * 为什么 ApplicationTask 要独立：
 *   OLED 刷一屏要几毫秒到几十毫秒（I2C），串口打印也要时间。
 *   如果和测距放一个任务里，测距周期会被显示拖歪。
 *
 * 为什么 HeartbeatTask 优先级最低：
 *   它只是"系统还活着"的指示，晚一两毫秒无所谓。
 *   反过来它还起一个作用：**故障时如果心跳还在闪，就说明调度器没死**。
 *
 * ============================ 报警方式：不用忙等待 ============================
 *
 * 题目明确要求"蜂鸣器的间歇报警不得通过长时间忙等待实现"。
 * 本工程用**时间戳比较**做非阻塞的蜂鸣器节奏：
 *   每次进 ApplicationTask 算一下 (now % 周期) 落在"响"段还是"停"段，
 *   要响就 BEEP_ON，要停就 BEEP_OFF，然后立刻 osDelay 让出 CPU。
 *   全程没有任何 while 空转。
 ******************************************************************************
 */
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

#include "app_shared.h"
#include "bsp_pins.h"
#include "hcsr04.h"
#include "oled.h"

#include <stdio.h>

extern UART_HandleTypeDef huart1;

/* ============================================================================
 * 同步对象与共享数据
 * ========================================================================== */
osMutexId_t      g_dist_mutex = NULL;
osSemaphoreId_t  g_echo_done  = NULL;
DistanceData     g_dist;

void App_SharedInit(void)
{
    /* 互斥量：保护 g_dist */
    g_dist_mutex = osMutexNew(NULL);

    /* ★ 二值信号量，**初始不可用**（max_count = 1，initial = 0）。
     * 这就是题目要求的"创建一个初始不可用的二值信号量"。 */
    g_echo_done = osSemaphoreNew(1u, 0u, NULL);

    if (g_dist_mutex == NULL || g_echo_done == NULL)
    {
        Error_Handler();
    }

    g_dist.pulse_us      = 0;
    g_dist.distance_cm   = 0;
    g_dist.level         = DIST_LEVEL_FAULT;
    g_dist.valid         = 0;
    g_dist.update_count  = 0;
    g_dist.timeout_count = 0;
}

void App_PublishDistance(uint32_t pulse_us, uint32_t cm, DistLevel lv)
{
    if (osMutexAcquire(g_dist_mutex, 10u) == osOK)
    {
        g_dist.pulse_us     = pulse_us;
        g_dist.distance_cm  = cm;
        g_dist.level        = lv;
        g_dist.valid        = 1;
        g_dist.update_count++;
        osMutexRelease(g_dist_mutex);
    }
}

void App_PublishTimeout(void)
{
    if (osMutexAcquire(g_dist_mutex, 10u) == osOK)
    {
        g_dist.valid   = 0;
        g_dist.level   = DIST_LEVEL_FAULT;
        g_dist.timeout_count++;
        osMutexRelease(g_dist_mutex);
    }
}

uint8_t App_GetDistance(DistanceData *out)
{
    uint8_t ok = 0;

    if (out == NULL) { return 0; }

    if (osMutexAcquire(g_dist_mutex, 10u) == osOK)
    {
        *out = g_dist;
        ok   = 1;
        osMutexRelease(g_dist_mutex);
    }
    return ok;
}

const char *App_LevelName(DistLevel lv)
{
    switch (lv)
    {
    case DIST_LEVEL_FAR:   return "FAR";
    case DIST_LEVEL_MID:   return "MID";
    case DIST_LEVEL_NEAR:  return "NEAR";
    default:               return "FAULT";
    }
}

/* ============================================================================
 * 任务句柄与属性
 * ========================================================================== */
osThreadId_t MeasureTaskHandle;
const osThreadAttr_t MeasureTask_attributes = {
  .name       = "MeasureTask",
  .stack_size = 256 * 4,
  .priority   = (osPriority_t) osPriorityAboveNormal,
};

osThreadId_t ApplicationTaskHandle;
const osThreadAttr_t ApplicationTask_attributes = {
  .name       = "ApplicationTask",
  .stack_size = 512 * 4,
  .priority   = (osPriority_t) osPriorityNormal,
};

osThreadId_t HeartbeatTaskHandle;
const osThreadAttr_t HeartbeatTask_attributes = {
  .name       = "HeartbeatTask",
  .stack_size = 128 * 4,
  .priority   = (osPriority_t) osPriorityLow,
};

void StartMeasureTask(void *argument);
void StartApplicationTask(void *argument);
void StartHeartbeatTask(void *argument);

/* ============================================================================
 * MX_FREERTOS_Init —— 创建三个任务
 * ========================================================================== */
void MX_FREERTOS_Init(void)
{
    /* ★ 必须先让内核进入 Ready 状态。CMSIS-RTOS2 的 osKernelStart() 会检查
     *   KernelState == osKernelReady，不调这一句它直接返回 osError、
     *   **不会启动调度器**，随后 main() 走进 Error_Handler 死循环。 */
    (void)osKernelInitialize();

    MeasureTaskHandle     = osThreadNew(StartMeasureTask,     NULL, &MeasureTask_attributes);
    ApplicationTaskHandle = osThreadNew(StartApplicationTask, NULL, &ApplicationTask_attributes);
    HeartbeatTaskHandle   = osThreadNew(StartHeartbeatTask,   NULL, &HeartbeatTask_attributes);

    if (MeasureTaskHandle == NULL || ApplicationTaskHandle == NULL ||
        HeartbeatTaskHandle == NULL)
    {
        Error_Handler();
    }
}

/* ============================================================================
 * 【任务 1】MeasureTask —— 触发测距 + 等信号量 + 算距离
 *
 * 核心就是这一句：
 *     osSemaphoreAcquire(g_echo_done, ECHO_TIMEOUT_MS)
 * 拿不到就阻塞 40ms，这期间 CPU 全给别的任务。
 * ========================================================================== */
void StartMeasureTask(void *argument)
{
    uint32_t next_tick;
    int      last_pulse_valid = -1;

    (void)argument;

    next_tick = osKernelGetTickCount();

    for (;;)
    {
        osStatus_t st;

        /* ① 清掉上一次的残留（迟到的中断、多余的信号量） */
        Hcsr04_ResetCapture();

        /* ② 发 10us 触发脉冲 */
        Hcsr04_Trigger();

        /* ③ ★ 阻塞等待捕获中断发来信号量；最多等 40ms */
        st = osSemaphoreAcquire(g_echo_done, ECHO_TIMEOUT_MS);

        if (st == osOK)
        {
            uint32_t pulse = Hcsr04_LastPulseUs();
            uint32_t cm    = Hcsr04_PulseToCm(pulse);
            DistLevel lv;

            /* HC-SR04 有效量程约 2cm ~ 400cm（脉宽 116us ~ 23200us）。
             * 太短多半是没接到回波，太长多半是噪声，都当无效。 */
            if (pulse < 100u || pulse > 25000u)
            {
                App_PublishTimeout();
                last_pulse_valid = 0;
            }
            else
            {
                if (cm > DIST_FAR_CM)       { lv = DIST_LEVEL_FAR;  }
                else if (cm > DIST_NEAR_CM) { lv = DIST_LEVEL_MID;  }
                else                        { lv = DIST_LEVEL_NEAR; }

                App_PublishDistance(pulse, cm, lv);
                last_pulse_valid = 1;
            }
        }
        else
        {
            /* ④ 超时：标记无效、累计故障次数，然后**照常进下一轮**
             *    不能在这里死等，否则显示/按键/心跳全停。 */
            App_PublishTimeout();
            last_pulse_valid = 0;
        }

        (void)last_pulse_valid;

        /* ⑤ 固定 200ms 周期。
         *    用 osDelayUntil 等价写法：按"下一次的绝对时刻"延时，
         *    不会因为测量耗时把周期越拖越长。 */
        next_tick += 200u;
        (void)osDelayUntil(next_tick);
    }
}

/* ============================================================================
 * 【任务 2】ApplicationTask —— 显示 / 报警 / 按键 / 串口
 *
 * 100ms 一次。所有动作都是"看一眼状态、动一下引脚、立刻返回"，
 * 没有任何阻塞等待。
 * ========================================================================== */
void StartApplicationTask(void *argument)
{
    DistanceData d;
    uint32_t     now;
    uint32_t     last_uart = 0;
    uint32_t     last_oled = 0;
    uint32_t     key_cnt   = 0;
    uint8_t      key_last  = 0;
    uint8_t      sound_on  = 1;      /* 声音报警开关，默认开 */
    char         buf[96];

    (void)argument;

    for (;;)
    {
        now = osKernelGetTickCount();

        if (!App_GetDistance(&d))
        {
            osDelay(100);
            continue;
        }

        /* ---------------- ① 按键：开关声音报警 ----------------
         * PA0 内部下拉，按下为高。这里做 3 次一致性消抖。 */
        {
            uint8_t k = (HAL_GPIO_ReadPin(KEY_PORT, KEY_PIN) == GPIO_PIN_SET) ? 1u : 0u;

            if (k == key_last)
            {
                if (key_cnt < 3u) { key_cnt++; }
            }
            else
            {
                key_cnt  = 0;
                key_last = k;
            }

            if (key_cnt == 3u)
            {
                key_cnt = 4u;              /* 防止重复触发 */
                sound_on = (uint8_t)!sound_on;
            }
            if (k == 0u && key_cnt == 4u)
            {
                key_cnt = 0;               /* 松开后重新允许触发 */
            }
        }

        /* ---------------- ② 指示灯 ---------------- */
        switch (d.level)
        {
        case DIST_LEVEL_FAR:                       /* 绿 */
            LED_OFF(LED_R_PORT, LED_R_PIN);
            LED_ON (LED_G_PORT, LED_G_PIN);
            break;

        case DIST_LEVEL_MID:                       /* 黄 = 红 + 绿 */
            LED_ON(LED_R_PORT, LED_R_PIN);
            LED_ON(LED_G_PORT, LED_G_PIN);
            break;

        case DIST_LEVEL_NEAR:                      /* 红 */
            LED_ON (LED_R_PORT, LED_R_PIN);
            LED_OFF(LED_G_PORT, LED_G_PIN);
            break;

        default:                                   /* 故障：红灯 200ms 闪 */
            LED_OFF(LED_G_PORT, LED_G_PIN);
            if ((now % 400u) < 200u) { LED_ON (LED_R_PORT, LED_R_PIN); }
            else                     { LED_OFF(LED_R_PORT, LED_R_PIN); }
            break;
        }

        /* ---------------- ③ 蜂鸣器：时间戳比较，非阻塞 ----------------
         * 每种等级一组 (响, 停) 的毫秒数，用 now % (响+停) 判断当前该响还是该停。 */
        {
            uint32_t on_ms = 0, off_ms = 0;

            if (sound_on)
            {
                switch (d.level)
                {
                case DIST_LEVEL_FAR:   on_ms = 0;   off_ms = 0;   break;  /* 不响 */
                case DIST_LEVEL_MID:   on_ms = 100; off_ms = 400; break;  /* 间歇 */
                case DIST_LEVEL_NEAR:  on_ms = 100; off_ms = 100; break;  /* 快速间歇 */
                default:               on_ms = 100; off_ms = 900; break;  /* 故障 */
                }
            }

            if (on_ms == 0u)
            {
                BEEP_OFF();
            }
            else if ((now % (on_ms + off_ms)) < on_ms)
            {
                BEEP_ON();
            }
            else
            {
                BEEP_OFF();
            }
        }

        /* ---------------- ④ OLED：每 200ms 刷一次 ----------------
         * 刷太勤没意义，还会占满 I2C。 */
        if ((now - last_oled) >= 200u)
        {
            last_oled = now;

            OLED_ShowStr(0, 0, "DIST:", OLED_SIZE_6X8);

            if (d.valid)
            {
                OLED_ShowNum(40, 0, d.distance_cm, OLED_SIZE_6X8);
                OLED_ShowStr(88, 0, "cm  ", OLED_SIZE_6X8);
            }
            else
            {
                OLED_ShowStr(40, 0, "----  ", OLED_SIZE_6X8);
            }

            OLED_ShowStr(0, 1, "LV:", OLED_SIZE_6X8);
            switch (d.level)
            {
            case DIST_LEVEL_FAR:  OLED_ShowStr(24, 1, "FAR   ", OLED_SIZE_6X8); break;
            case DIST_LEVEL_MID:  OLED_ShowStr(24, 1, "MID   ", OLED_SIZE_6X8); break;
            case DIST_LEVEL_NEAR: OLED_ShowStr(24, 1, "NEAR  ", OLED_SIZE_6X8); break;
            default:              OLED_ShowStr(24, 1, "FAULT ", OLED_SIZE_6X8); break;
            }

            OLED_ShowStr(0, 2, "BEEP:", OLED_SIZE_6X8);
            OLED_ShowStr(40, 2, sound_on ? "ON " : "OFF", OLED_SIZE_6X8);

            OLED_ShowStr(0, 3, "OK:", OLED_SIZE_6X8);
            OLED_ShowNum(24, 3, d.update_count, OLED_SIZE_6X8);

            OLED_ShowStr(0, 4, "TO:", OLED_SIZE_6X8);
            OLED_ShowNum(24, 4, d.timeout_count, OLED_SIZE_6X8);

            OLED_ShowStr(0, 6, "KEY1: sound", OLED_SIZE_6X8);
        }

        /* ---------------- ⑤ 串口：每 500ms 一行 ---------------- */
        if ((now - last_uart) >= 500u)
        {
            int n;

            last_uart = now;

            if (d.valid)
            {
                n = snprintf(buf, sizeof(buf),
                             "[DIST] %lu cm  pulse=%lu us  level=%s  beep=%s  ok=%lu  to=%lu\r\n",
                             (unsigned long)d.distance_cm,
                             (unsigned long)d.pulse_us,
                             App_LevelName(d.level),
                             sound_on ? "ON" : "OFF",
                             (unsigned long)d.update_count,
                             (unsigned long)d.timeout_count);
            }
            else
            {
                n = snprintf(buf, sizeof(buf),
                             "[DIST] --- cm  level=%s  timeout/echo lost  ok=%lu  to=%lu\r\n",
                             App_LevelName(d.level),
                             (unsigned long)d.update_count,
                             (unsigned long)d.timeout_count);
            }

            if (n > 0)
            {
                HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)n, 100);
            }
        }

        osDelay(100);
    }
}

/* ============================================================================
 * 【任务 3】HeartbeatTask —— 心跳灯
 *
 * 每 100ms 翻转 PH12（蓝灯）。它和测距、显示完全独立：
 * 只要这个灯还在闪，就说明调度器没被卡死。
 * ========================================================================== */
void StartHeartbeatTask(void *argument)
{
    (void)argument;

    for (;;)
    {
        HAL_GPIO_TogglePin(LED_B_PORT, LED_B_PIN);
        osDelay(100);
    }
}

/* ============================================================================
 * 内核钩子
 * ========================================================================== */
void vAssertCalled(const char *pcFile, uint32_t ulLine)
{
    (void)pcFile;
    (void)ulLine;

    taskDISABLE_INTERRUPTS();
    for (;;) { }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;

    taskDISABLE_INTERRUPTS();
    for (;;) { }
}

void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    for (;;) { }
}

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
