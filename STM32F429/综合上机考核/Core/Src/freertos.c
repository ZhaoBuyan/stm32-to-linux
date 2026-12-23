/**
 ******************************************************************************
 * @file    freertos.c
 * @brief   综合上机考核：基于 FreeRTOS 的双通道数据采集与阈值报警系统
 *
 * ============================ 架构 ============================
 *
 *   TaskA (200ms)  ──┐ 消息队列 q_msg
 *   TaskB (500ms)  ──┼─────────────►  ProcTask（数据处理 + 串口输出）
 *   TaskKey(10ms)  ──┘                 │
 *                                      ├─ 事件组 BIT0/BIT1（A/B 超限）
 *                                      ├─ 3 秒单次软件定时器（PENDING -> ALARM）
 *                                      └─ RGB LED
 *
 * 消息结构：{ 通道号, 数值 }。通道号 0=A、1=B、0xFF=按键事件。
 * 采集任务用 osDelayUntil 阻塞等待周期；处理任务用 osMessageQueueGet 阻塞等待消息，
 * 完全没有忙轮询。
 *
 * ============================ 状态 ============================
 *   WAIT      任一路尚无有效值（输出 -1）      LED 灭
 *   DISABLED  KEY1 禁用报警                    LED 灭
 *   NORMAL    两路都未超限                     绿
 *   WARNING   仅 A 或仅 B 超限                 黄（红+绿）
 *   PENDING   两路同时超限，3 秒计时中         蓝
 *   ALARM     双超限持续满 3 秒                红
 ******************************************************************************
 */
#include "FreeRTOS.h"
#include "task.h"
#include "event_groups.h"
#include "main.h"
#include "cmsis_os.h"

#include "bsp_pins.h"
#include "adc_pot.h"
#include "ap3216c.h"

#include <stdio.h>

extern UART_HandleTypeDef huart1;

/* ============================================================================
 * 定义
 * ========================================================================== */
#define MSG_CH_A          0u
#define MSG_CH_B          1u
#define MSG_CH_KEY        0xFFu

#define EVT_BIT_A         (1u << 0)   /* BIT0：通道 A 超限 */
#define EVT_BIT_B         (1u << 1)   /* BIT1：通道 B 超限 */
#define EVT_BOTH          (EVT_BIT_A | EVT_BIT_B)

typedef struct
{
    uint8_t  ch;        /* 通道号 */
    int32_t  value;     /* 数值；-1 表示无效 */
} Msg_t;

typedef enum
{
    ST_WAIT = 0,
    ST_NORMAL,
    ST_WARNING,
    ST_PENDING,
    ST_ALARM,
    ST_DISABLED
} AlertState;

/* ============================================================================
 * 同步对象与状态
 * ========================================================================== */
static osMessageQueueId_t  q_msg;
static EventGroupHandle_t  evt_grp;
static osTimerId_t         tmr_alarm;
static osMutexId_t         st_mutex;

static AlertState s_state = ST_WAIT;
static uint8_t    s_a_valid = 0;
static uint8_t    s_b_valid = 0;
static int32_t    s_a = -1;
static int32_t    s_b = -1;
static uint8_t    s_disabled = 0;
static uint8_t    s_alarm_active = 0;
static uint8_t    s_timer_running = 0;

/* ============================================================================
 * 工具
 * ========================================================================== */
static const char *StateName(AlertState st)
{
    switch (st)
    {
    case ST_NORMAL:   return "NORMAL";
    case ST_WARNING:  return "WARNING";
    case ST_PENDING:  return "PENDING";
    case ST_ALARM:    return "ALARM";
    case ST_DISABLED: return "DISABLED";
    default:          return "WAIT";
    }
}

static void ApplyLeds(AlertState st)
{
    /* 先全灭 */
    LED_OFF(LED_R_PORT, LED_R_PIN);
    LED_OFF(LED_G_PORT, LED_G_PIN);
    LED_OFF(LED_B_PORT, LED_B_PIN);

    switch (st)
    {
    case ST_NORMAL:
        LED_ON(LED_G_PORT, LED_G_PIN);                 /* 绿 */
        break;
    case ST_WARNING:
        LED_ON(LED_R_PORT, LED_R_PIN);
        LED_ON(LED_G_PORT, LED_G_PIN);                 /* 黄 = 红+绿 */
        break;
    case ST_PENDING:
        LED_ON(LED_B_PORT, LED_B_PIN);                 /* 蓝 */
        break;
    case ST_ALARM:
        LED_ON(LED_R_PORT, LED_R_PIN);                 /* 红 */
        break;
    default:
        break;                                        /* WAIT/DISABLED：全灭 */
    }
}

/* ============================================================================
 * 状态机（调用时必须持有 st_mutex）
 * ========================================================================== */
static void UpdateStateLocked(void)
{
    EventBits_t bits;

    /* 任一路还没有有效值：不判断报警，LED 灭，状态 WAIT */
    if (!s_a_valid || !s_b_valid)
    {
        if (s_timer_running)
        {
            osTimerStop(tmr_alarm);
            s_timer_running = 0;
        }
        s_alarm_active = 0;
        s_state = ST_WAIT;
        ApplyLeds(s_state);
        return;
    }

    /* 报警被禁用 */
    if (s_disabled)
    {
        if (s_timer_running)
        {
            osTimerStop(tmr_alarm);
            s_timer_running = 0;
        }
        s_alarm_active = 0;
        s_state = ST_DISABLED;
        ApplyLeds(s_state);
        return;
    }

    bits = xEventGroupGetBits(evt_grp);

    if (s_alarm_active)
    {
        /* 报警中：一路恢复就退出报警 */
        if ((bits & EVT_BOTH) != EVT_BOTH)
        {
            s_alarm_active = 0;
        }
        else
        {
            s_state = ST_ALARM;
            ApplyLeds(s_state);
            return;
        }
    }

    if (s_timer_running)
    {
        if ((bits & EVT_BOTH) == EVT_BOTH)
        {
            /* 计时中仍双超限：保持 PENDING，**不重启定时器** */
            s_state = ST_PENDING;
            ApplyLeds(s_state);
            return;
        }
        /* 任一路恢复：取消计时 */
        osTimerStop(tmr_alarm);
        s_timer_running = 0;
    }

    if ((bits & EVT_BOTH) == EVT_BOTH)
    {
        /* 双超限：启动 3 秒单次定时器，进入 PENDING */
        (void)osTimerStart(tmr_alarm, pdMS_TO_TICKS(ALARM_DELAY_MS));
        s_timer_running = 1;
        s_state = ST_PENDING;
    }
    else if (bits & EVT_BOTH)
    {
        s_state = ST_WARNING;
    }
    else
    {
        s_state = ST_NORMAL;
    }

    ApplyLeds(s_state);
}

/* ============================================================================
 * 3 秒单次定时器回调（在定时器服务任务里运行，不是中断）
 *
 * 到期时**复核当前条件**：仍然有效、未禁用、两路都还超限，才进入 ALARM。
 * ========================================================================== */
static void AlarmTimerCallback(void *argument)
{
    EventBits_t bits;

    (void)argument;

    if (osMutexAcquire(st_mutex, osWaitForever) != osOK) { return; }

    s_timer_running = 0;

    bits = xEventGroupGetBits(evt_grp);

    if (!s_disabled && s_a_valid && s_b_valid &&
        ((bits & EVT_BOTH) == EVT_BOTH))
    {
        s_alarm_active = 1;
        s_state = ST_ALARM;
    }
    else
    {
        /* 条件已不满足，重新算一个合法状态 */
        UpdateStateLocked();
    }

    ApplyLeds(s_state);
    osMutexRelease(st_mutex);
}

/* ============================================================================
 * 处理一条消息（调用时必须持有 st_mutex 之前先拿锁）
 * ========================================================================== */
static void HandleMessage(Msg_t *m)
{
    if (osMutexAcquire(st_mutex, osWaitForever) != osOK) { return; }

    if (m->ch == MSG_CH_A)
    {
        s_a       = m->value;
        s_a_valid = (m->value >= 0 && m->value <= 4095) ? 1u : 0u;
        if (s_a_valid && (uint32_t)m->value >= THRESH_A)
        {
            xEventGroupSetBits(evt_grp, EVT_BIT_A);
        }
        else
        {
            xEventGroupClearBits(evt_grp, EVT_BIT_A);
        }
        UpdateStateLocked();
    }
    else if (m->ch == MSG_CH_B)
    {
        s_b       = m->value;
        s_b_valid = (m->value >= 0 && m->value <= 65535) ? 1u : 0u;
        if (s_b_valid && (uint32_t)m->value >= THRESH_B)
        {
            xEventGroupSetBits(evt_grp, EVT_BIT_B);
        }
        else
        {
            xEventGroupClearBits(evt_grp, EVT_BIT_B);
        }
        UpdateStateLocked();
    }
    else if (m->ch == MSG_CH_KEY)
    {
        /* KEY1：禁用/启用报警 */
        s_disabled = (uint8_t)(!s_disabled);

        if (s_disabled)
        {
            if (s_timer_running)
            {
                osTimerStop(tmr_alarm);
                s_timer_running = 0;
            }
            s_alarm_active = 0;
        }
        /* 恢复时 UpdateStateLocked 会重新判断：双超限则重新计时 3 秒 */
        UpdateStateLocked();
    }

    osMutexRelease(st_mutex);
}

/* ============================================================================
 * 任务句柄与属性
 * ========================================================================== */
osThreadId_t TaskAHandle;
const osThreadAttr_t TaskA_attributes = {
  .name       = "TaskA",
  .stack_size = 256 * 4,
  .priority   = (osPriority_t) osPriorityAboveNormal,
};

osThreadId_t TaskBHandle;
const osThreadAttr_t TaskB_attributes = {
  .name       = "TaskB",
  .stack_size = 384 * 4,
  .priority   = (osPriority_t) osPriorityAboveNormal,
};

osThreadId_t TaskProcHandle;
const osThreadAttr_t TaskProc_attributes = {
  .name       = "ProcTask",
  .stack_size = 512 * 4,
  .priority   = (osPriority_t) osPriorityNormal,
};

osThreadId_t TaskKeyHandle;
const osThreadAttr_t TaskKey_attributes = {
  .name       = "TaskKey",
  .stack_size = 128 * 4,
  .priority   = (osPriority_t) osPriorityBelowNormal,
};

void StartTaskA(void *argument);
void StartTaskB(void *argument);
void StartTaskProc(void *argument);
void StartTaskKey(void *argument);

/* ============================================================================
 * 初始化：创建消息队列、事件组、定时器、互斥量、4 个任务
 * ========================================================================== */
void MX_FREERTOS_Init(void)
{
    /* ★ 必须先让内核进入 Ready 状态。CMSIS-RTOS2 的 osKernelStart() 会检查
     *   KernelState == osKernelReady，不调这一句它直接返回 osError、
     *   **不会启动调度器**，随后 main() 走进 Error_Handler 死循环。 */
    (void)osKernelInitialize();

    /* 消息队列：深度 16，每条 8 字节（通道号 + 数值）*/
    q_msg = osMessageQueueNew(16u, sizeof(Msg_t), NULL);

    /* 事件组：BIT0/BIT1 表示 A/B 超限 */
    evt_grp = xEventGroupCreate();

    /* 互斥量：保护状态机 */
    st_mutex = osMutexNew(NULL);

    /* 3 秒单次软件定时器：osTimerOnce */
    tmr_alarm = osTimerNew(AlarmTimerCallback, osTimerOnce, NULL, NULL);

    if (q_msg == NULL || evt_grp == NULL || st_mutex == NULL || tmr_alarm == NULL)
    {
        Error_Handler();
    }

    /* 上电默认启用报警，状态 WAIT（尚未有有效数据） */
    s_disabled = 0;
    s_state    = ST_WAIT;
    ApplyLeds(s_state);

    TaskAHandle    = osThreadNew(StartTaskA,    NULL, &TaskA_attributes);
    TaskBHandle    = osThreadNew(StartTaskB,    NULL, &TaskB_attributes);
    TaskProcHandle = osThreadNew(StartTaskProc, NULL, &TaskProc_attributes);
    TaskKeyHandle  = osThreadNew(StartTaskKey,  NULL, &TaskKey_attributes);

    if (TaskAHandle == NULL || TaskBHandle == NULL ||
        TaskProcHandle == NULL || TaskKeyHandle == NULL)
    {
        Error_Handler();
    }
}

/* ============================================================================
 * 【任务 A】200ms 采集电位器
 * ========================================================================== */
void StartTaskA(void *argument)
{
    uint32_t next = osKernelGetTickCount();

    (void)argument;

    for (;;)
    {
        Msg_t m;
        uint16_t raw = Pot_ReadRaw();

        m.ch    = MSG_CH_A;
        m.value = (raw <= 4095u) ? (int32_t)raw : -1;
        (void)osMessageQueuePut(q_msg, &m, 0u, 0u);

        next += PERIOD_A_MS;
        (void)osDelayUntil(next);
    }
}

/* ============================================================================
 * 【任务 B】500ms 采集 AP3216C 环境光
 * ========================================================================== */
void StartTaskB(void *argument)
{
    uint32_t next = osKernelGetTickCount();

    (void)argument;

    for (;;)
    {
        Msg_t    m;
        uint16_t als = 0;

        m.ch = MSG_CH_B;

        if (Ap3216c_ReadAls(&als) == 0u)
        {
            m.value = (int32_t)als;
        }
        else
        {
            m.value = -1;                   /* 读取失败：无效值 */
        }
        (void)osMessageQueuePut(q_msg, &m, 0u, 0u);

        next += PERIOD_B_MS;
        (void)osDelayUntil(next);
    }
}

/* ============================================================================
 * 【任务 Proc】处理消息 + 每 500ms 输出一行
 *
 * 用 osMessageQueueGet 的**超时**阻塞等待：有消息立刻处理，
 * 没消息就阻塞到下一个输出时刻。没有任何忙等。
 * ========================================================================== */
void StartTaskProc(void *argument)
{
    uint32_t next_out = osKernelGetTickCount();

    (void)argument;

    for (;;)
    {
        uint32_t now  = osKernelGetTickCount();
        int32_t  wait = (int32_t)(next_out - now);

        if (wait > 0)
        {
            Msg_t m;
            if (osMessageQueueGet(q_msg, &m, NULL, (uint32_t)wait) == osOK)
            {
                HandleMessage(&m);
                continue;
            }
        }

        /* 到点：输出一行 DATA,毫秒时间戳,A值,B值,状态 */
        {
            char     buf[80];
            int      n;
            int32_t  a, b;
            AlertState st;

            if (osMutexAcquire(st_mutex, osWaitForever) == osOK)
            {
                st = s_state;
                a  = s_a_valid ? s_a : -1;
                b  = s_b_valid ? s_b : -1;
                osMutexRelease(st_mutex);
            }
            else
            {
                st = ST_WAIT;
                a  = -1;
                b  = -1;
            }

            n = snprintf(buf, sizeof(buf), "DATA,%lu,%ld,%ld,%s\r\n",
                         (unsigned long)osKernelGetTickCount(),
                         (long)a, (long)b, StateName(st));
            if (n > 0)
            {
                if ((size_t)n > sizeof(buf) - 1u) { n = (int)(sizeof(buf) - 1u); }
                HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)n, 100u);
            }
        }

        next_out += PERIOD_OUT_MS;
        if ((int32_t)(osKernelGetTickCount() - next_out) > 0)
        {
            next_out = osKernelGetTickCount() + PERIOD_OUT_MS;
        }
    }
}

/* ============================================================================
 * 【任务 Key】KEY1 扫描 + 消抖（10ms 一次，连续 3 次一致才认）
 *
 * 按下沿发一条消息给 ProcTask（通道 0xFF），
 * 状态机统一在 ProcTask 里改，避免多任务同时动状态。
 * ========================================================================== */
void StartTaskKey(void *argument)
{
    uint8_t last = 0;
    uint8_t cnt  = 0;

    (void)argument;

    for (;;)
    {
        uint8_t k = (HAL_GPIO_ReadPin(KEY_PORT, KEY_PIN) == GPIO_PIN_SET) ? 1u : 0u;

        if (k == last)
        {
            if (cnt < 3u) { cnt++; }
        }
        else
        {
            cnt  = 0;
            last = k;
        }

        if (cnt == 3u)
        {
            cnt = 4u;                               /* 防止重复触发 */
            if (k != 0u)
            {
                Msg_t m;
                m.ch    = MSG_CH_KEY;
                m.value = 1;
                (void)osMessageQueuePut(q_msg, &m, 0u, 0u);
            }
        }

        osDelay(10u);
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
