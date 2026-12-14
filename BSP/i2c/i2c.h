#ifndef __I2C_H__
#define __I2C_H__
#include "main.h"

/* 通过程序模拟实现I2C总线的时序和协议
 * GPIOB ---> APB2
 * SCL ---> PB8，SDA ---> PB9。不可与硬件 I2C1 同时使用。
 * */

#define SOFT_I2C_SCL GPIO_PIN_8
#define SOFT_I2C_SDA GPIO_PIN_9

#define SET_SDA_OUT()                   \
	do{                                 \
		GPIO_InitTypeDef GPIO_Init = {0};  \
		GPIO_Init.Pin = SOFT_I2C_SDA;  \
		GPIO_Init.Mode = GPIO_MODE_OUTPUT_OD;  \
		GPIO_Init.Pull = GPIO_NOPULL;   \
		GPIO_Init.Speed = GPIO_SPEED_FREQ_HIGH;   \
		HAL_GPIO_Init(GPIOB, &GPIO_Init);   \
	} while (0)
	
#define SET_SDA_IN()                    \
	do {                                   \
		GPIO_InitTypeDef GPIO_Init = {0};  \
		GPIO_Init.Pin = SOFT_I2C_SDA;  \
		GPIO_Init.Mode = GPIO_MODE_INPUT ;  \
		GPIO_Init.Pull = GPIO_PULLUP;   /*修改：开启内部上拉*/ \
		HAL_GPIO_Init(GPIOB, &GPIO_Init);   \
	} while (0)


#define I2C_SCL_H()                 \
	do {                              \
		HAL_GPIO_WritePin(GPIOB, SOFT_I2C_SCL, GPIO_PIN_SET); \
	} while (0)
	
#define I2C_SCL_L()                \
	do {                              \
		HAL_GPIO_WritePin(GPIOB, SOFT_I2C_SCL, GPIO_PIN_RESET); \
	} while (0)

#define I2C_SDA_H()                 \
	do {                               \
		HAL_GPIO_WritePin(GPIOB, SOFT_I2C_SDA, GPIO_PIN_SET); \
	} while (0)
	
#define I2C_SDA_L()                \
	do {                              \
		HAL_GPIO_WritePin(GPIOB, SOFT_I2C_SDA, GPIO_PIN_RESET); \
	} while (0)

#define I2C_SDA_READ() HAL_GPIO_ReadPin(GPIOB, SOFT_I2C_SDA)


/*
 * 函数名：i2c_init
 * 函数功能：初始化模拟 I2C 总线引脚并释放总线
 * 函数参数：无
 * 函数返回值：无
 * */
void i2c_init(void);
/*
 * 函数名：i2c_start
 * 函数功能：模拟i2c开始信号的时序
 * 函数参数：无
 * 函数返回值：无
 * */
void i2c_start(void);
/*
 * 函数名：i2c_stop
 * 函数功能：模拟i2c停止信号的时序
 * 函数参数：无
 * 函数返回值：无
 * */
void i2c_stop(void);
/*
 * 函数名：i2c_write_byte
 * 函数功能：高位在前发送一个字节
 * 函数参数：dat：待发送的数据
 * 函数返回值：无
 * */
void i2c_write_byte(unsigned char dat);
/*
 * 函数名：i2c_read_byte
 * 函数功能：高位在前接收一个字节
 * 函数参数：无
 * 函数返回值：接收到的八位数据
 * */
unsigned char i2c_read_byte(void);
/*
 * 函数名：i2c_wait_ack
 * 函数功能：在第九个时钟周期读取从机应答
 * 函数参数：无
 * 函数返回值：0 表示应答，1 表示未应答
 * */
unsigned char i2c_wait_ack(void);
/*
 * 函数名：i2c_send_ack
 * 函数功能：主机发送应答信号，通知从机继续传输
 * 函数参数：无
 * 函数返回值：无
 * */
void i2c_send_ack(void);
/*
 * 函数名：i2c_send_nack
 * 函数功能：主机发送非应答信号，通知从机结束传输
 * 函数参数：无
 * 函数返回值：无
 * */
void i2c_send_nack(void);

#endif
