/**
 ******************************************************************************
 * @file    adc_pot.h
 * @brief   通道 A：板载电位器（PC3 / ADC1_IN13）采集
 ******************************************************************************
 */
#ifndef __ADC_POT_H
#define __ADC_POT_H

#include <stdint.h>

/* 初始化 ADC1 + PC3（模拟输入） */
void Pot_Init(void);

/* 读一次原始值（0~4095）。失败返回 0xFFFF（>4095，视为无效值） */
uint16_t Pot_ReadRaw(void);

#endif /* __ADC_POT_H */
