#ifndef TM1650_H
#define TM1650_H
#include "stm32f1xx_hal.h"

/*
 * 函数名：TM1650_Init
 * 函数功能：在 PB8/PB9 启用硬件 I2C1 键盘扫描
 * 函数参数：无
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef TM1650_Init(void);
/*
 * 函数名：TM1650_ReadKeyRaw
 * 函数功能：读取原始键码，连续出错后按轮询节拍定期重新探测
 * 函数参数：key：原始键码输出地址
 * 函数返回值：成功返回 HAL_OK，等待重试返回 HAL_BUSY，其余失败返回总线错误状态
 * */
HAL_StatusTypeDef TM1650_ReadKeyRaw(uint8_t *key);
/*
 * 函数名：TM1650_GetBusMode
 * 函数功能：查询键盘使用的总线
 * 函数参数：无
 * 函数返回值：0 表示未连接，1 表示 PB8/PB9 硬件 I2C1 已连接
 * */
uint8_t TM1650_GetBusMode(void);
/*
 * 函数名：TM1650_Read_KEY
 * 函数功能：读取原始按键值
 * 函数参数：无
 * 函数返回值：成功返回键码，读取失败返回 0
 * */
uint8_t TM1650_Read_KEY(void);
/*
 * 函数名：TM1650_Gte_KEY
 * 函数功能：将按键值转换为行列编号
 * 函数参数：无
 * 函数返回值：十位为行号，个位为列号，均从 1 开始；无有效按键返回 0
 * */
uint32_t TM1650_Gte_KEY(void);
#endif
