#ifndef __DELAY_H
#define __DELAY_H

#include "stm32f1xx.h"

#define SYS_SUPPORT_OS          0

/*
 * 函数名：delay_init
 * 函数功能：根据系统时钟初始化延时参数
 * 函数参数：sysclk：系统时钟频率（MHz）
 * 函数返回值：无
 * */
void delay_init(uint16_t sysclk);
/*
 * 函数名：delay_ms
 * 函数功能：按毫秒延时
 * 函数参数：nms：延时毫秒数
 * 函数返回值：无
 * */
void delay_ms(uint16_t nms);
/*
 * 函数名：delay_us
 * 函数功能：按微秒延时
 * 函数参数：nus：延时微秒数
 * 函数返回值：无
 * */
void delay_us(uint32_t nus);

#if (!SYS_SUPPORT_OS)                   /* 如果不支持OS */
/*
 * 函数名：HAL_Delay
 * 函数功能：为 HAL 提供毫秒延时
 * 函数参数：Delay：延时毫秒数
 * 函数返回值：无
 * */
void HAL_Delay(uint32_t Delay);
#endif

#endif
