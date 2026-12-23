/**
 ******************************************************************************
 * @file    ap3216c.c
 * @brief   通道 B：AP3216C 环境光（I2C1 7 位地址 0x1E）
 *
 * 寄存器（与 骑行记录仪_V1.0/Drivers/light/ap3216c.c 一致）：
 *   0x00  SYSTEM  写 0x03 = ALS + PS + IR 同时工作
 *   0x0C  ALS_LOW / 0x0D ALS_HIGH  16 位原始计数
 *
 * 时序：写 SYSTEM 启动转换后要等一次转换完成（约 100ms），
 *       这里按老驱动同样取 120ms。
 *
 * ⚠️ 这个 read 内部会 osDelay 120ms，它只能在**任务**里调用，
 *    不能在中断或调度器启动前调用。所以 Init 只写寄存器并做一次
 *    短延时；完整的"等转换 + 读结果"放在采集任务里。
 ******************************************************************************
 */
#include "ap3216c.h"

#include "main.h"
#include "cmsis_os.h"

extern I2C_HandleTypeDef hi2c1;

#define REG_SYSTEM  0x00u
#define REG_ALS_LOW 0x0Cu
#define MODE_ALS_PS_IR  0x03u

#define AP_ADDR_8BIT(addr7)  ((uint16_t)((addr7) << 1))

static I2C_HandleTypeDef *s_i2c;

static uint8_t write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2];
    buf[0] = reg;
    buf[1] = val;
    return (HAL_I2C_Master_Transmit(s_i2c, AP_ADDR_8BIT(0x1Eu),
                                    buf, 2u, 20u) == HAL_OK) ? 0u : 1u;
}

void Ap3216c_Init(void)
{
    s_i2c = &hi2c1;

    /* 先软复位（0x04），再切到 ALS+PS+IR 模式 */
    (void)write_reg(REG_SYSTEM, 0x04u);
    /* 复位需要一点时间；此时还没起调度器，用 HAL_Delay 安全 */
    HAL_Delay(20);
    (void)write_reg(REG_SYSTEM, MODE_ALS_PS_IR);
    HAL_Delay(20);
}

uint8_t Ap3216c_ReadAls(uint16_t *out)
{
    uint8_t buf[2];
    uint8_t reg = REG_ALS_LOW;

    if (out == 0) { return 1u; }

    /* 重新触发一次转换（保证拿到的是新数据） */
    if (write_reg(REG_SYSTEM, MODE_ALS_PS_IR) != 0u) { return 1u; }

    /* 等转换完成（任务上下文，阻塞让出 CPU） */
    osDelay(120u);

    /* 从 0x0C 连续读 2 字节：低字节在前 */
    if (HAL_I2C_Master_Transmit(s_i2c, AP_ADDR_8BIT(0x1Eu),
                                &reg, 1u, 20u) != HAL_OK)
    {
        return 1u;
    }
    if (HAL_I2C_Master_Receive(s_i2c, AP_ADDR_8BIT(0x1Eu),
                               buf, 2u, 20u) != HAL_OK)
    {
        return 1u;
    }

    *out = (uint16_t)(((uint16_t)buf[1] << 8) | (uint16_t)buf[0]);
    return 0u;
}
