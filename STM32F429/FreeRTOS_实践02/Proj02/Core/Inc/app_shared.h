/**
 ******************************************************************************
 * @file    app_shared.h
 * @brief   任务之间共享的数据结构与同步对象
 *
 * ============================ 本工程的同步设计 ============================
 *
 *   ┌─────────────┐  二值信号量（初始不可用）
 *   │  TIM3 捕获  │──────────────► MeasureTask
 *   │   中断 ISR  │  osSemaphoreRelease
 *   └─────────────┘
 *
 *   MeasureTask ──写──► g_dist ◄──读── ApplicationTask
 *                         ▲
 *                    互斥量保护
 *
 * 为什么共享变量要加互斥量：
 *   g_dist 有 6 个字段，32 位 MCU 一次只能原子地读写 4 字节。
 *   如果 ApplicationTask 正在读 distance_cm 时被 MeasureTask 打断，
 *   就可能读到"新的距离 + 旧的等级"这种半新半旧的数据。
 *   加锁保证一个任务看到的永远是一次完整更新之后的状态。
 *
 * ⚠️ 题目明确要求：**不允许**只用全局标志位轮询来代替信号量。
 *    本工程用真正的二值信号量，测距任务拿不到就阻塞让出 CPU。
 ******************************************************************************
 */
#ifndef __APP_SHARED_H
#define __APP_SHARED_H

#include <stdint.h>
#include "cmsis_os.h"

/* ---------------- 报警等级 ---------------- */
typedef enum
{
    DIST_LEVEL_FAR   = 0,   /* > 50 cm        绿         不报警 */
    DIST_LEVEL_MID   = 1,   /* 20 ~ 50 cm     黄         间歇报警 */
    DIST_LEVEL_NEAR  = 2,   /* <= 20 cm       红         快速间歇报警 */
    DIST_LEVEL_FAULT = 3    /* 超时 / 数据无效             故障策略 */
} DistLevel;

/* ---------------- 共享的测距结果 ---------------- */
typedef struct
{
    uint32_t  pulse_us;         /* 回波高电平宽度（us） */
    uint32_t  distance_cm;      /* 换算出的距离（cm） */
    DistLevel level;            /* 报警等级 */
    uint8_t   valid;            /* 1 = 本次测量有效 */
    uint32_t  update_count;     /* 有效测量次数 */
    uint32_t  timeout_count;    /* 超时/失败次数 */
} DistanceData;

/* ---------------- 同步对象（全部在 App_SharedInit 里创建）---------------- */
extern osMutexId_t      g_dist_mutex;    /* 保护 g_dist */
extern osSemaphoreId_t  g_echo_done;     /* 二值信号量：一次测距完成 */

extern DistanceData     g_dist;

/* 创建互斥量与信号量。
 * ⚠️ 必须在任何会用到它们的中断/任务启动之前调用：
 *    放 main() 里，紧跟 HAL_Init + 时钟之后。 */
void App_SharedInit(void);

/* 以下三个函数内部自动加锁，调用方不用管锁 */
void    App_PublishDistance(uint32_t pulse_us, uint32_t cm, DistLevel lv);
void    App_PublishTimeout(void);
uint8_t App_GetDistance(DistanceData *out);

const char *App_LevelName(DistLevel lv);

#endif /* __APP_SHARED_H */
