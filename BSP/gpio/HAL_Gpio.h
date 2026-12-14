#ifndef __HAL_GPIO_H__
#define __HAL_GPIO_H__


#include "main.h"

// 1. GPIOC和RCC寄存器的封装
typedef struct {
    volatile unsigned int CRL;
    volatile unsigned int CRH;
    volatile unsigned int IDR;
    volatile unsigned int ODR;
    volatile unsigned int BSRR;
    volatile unsigned int BRR;
    volatile unsigned int LCKR;
} gpio_t;

#define  GPIO_A   ((gpio_t *)0x40010800)
#define  GPIO_B   ((gpio_t *)0x40010C00)
#define  GPIO_C   ((gpio_t *)0x40011000)
#define  GPIO_D   ((gpio_t *)0x40011400)
#define  GPIO_E   ((gpio_t *)0x40011800)

#define RCC_APB2ENR  (*(volatile unsigned int *)0x40021018)

// 16位的数据，每个bit位表示一个gpio引脚，
// 如果bit位为1，表示配置这个引脚，如果为0，表示不配置这个引脚
#define  gpio_pin_0    0x0001
#define  gpio_pin_1    0x0002
#define  gpio_pin_2    0x0004
#define  gpio_pin_3    0x0008

#define  gpio_pin_4    0x0010
#define  gpio_pin_5    0x0020
#define  gpio_pin_6    0x0040
#define  gpio_pin_7    0x0080

#define  gpio_pin_8    0x0100
#define  gpio_pin_9    0x0200
#define  gpio_pin_10   0x0400
#define  gpio_pin_11   0x0800

#define  gpio_pin_12   0x1000
#define  gpio_pin_13   0x2000
#define  gpio_pin_14   0x4000
#define  gpio_pin_15   0x8000

#define  GPIO_INPUT_MODE   0
#define  GPIO_OUTPUT_MODE_10MHZ   1
#define  GPIO_OUTPUT_MODE_2MHZ    2
#define  GPIO_OUTPUT_MODE_50MHZ   3

#define  GPIO_ANALG_MODE   0
#define  GPIO_INPUT_FLOAT_MODE  1
#define  GPIO_INPUT_PUPD_MODE  2

#define  GPIO_PUSHPULL_OUTPUT_MODE  0
#define  GPIO_OPENDRAIN_OUTPUT_MODE 1
#define  GPIO_AF_PP_OUTPUT_MODE  2
#define  GPIO_AF_OD_OUTPUT_MODE  3

#define  GPIO_PULL_UP    1
#define  GPIO_PULL_DOWN  0

typedef  enum {
	GPIO_Reset = 0,
	GPIO_Set
} gpioStateVal_t;

typedef struct {
	unsigned int pin;  // 哪个引脚
	unsigned int mode; // 引脚的模式
	unsigned int cnf;  // 引脚的配置
	unsigned int pupd; // 上下拉电阻
}	gpioInit_t;  // GPIO初始化的结构体

/*
 * 函数名：hal_gpio_init
 * 函数功能：初始化指定端口的引脚模式及上下拉配置
 * 函数参数：GPIOx：端口地址；gpioInit：引脚配置
 * 函数返回值：无
 * */
void hal_gpio_init(gpio_t *GPIOx, gpioInit_t *gpioInit);

/*
 * 函数名：hal_gpio_writePin
 * 函数功能：设置选中引脚的输出电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码；pinVal：输出电平
 * 函数返回值：无
 * */
void hal_gpio_writePin(gpio_t *GPIOx, unsigned int pins, gpioStateVal_t pinVal);

/*
 * 函数名：hal_gpio_readPin
 * 函数功能：读取选中引脚的输入电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码
 * 函数返回值：任一选中位为高时返回置位状态，否则返回复位状态
 * */
gpioStateVal_t hal_gpio_readPin(gpio_t *GPIOx, unsigned int pins);

/*
 * 函数名：hal_gpio_togglePin
 * 函数功能：翻转选中引脚的输出电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码
 * 函数返回值：无
 * */
void hal_gpio_togglePin(gpio_t *GPIOx, unsigned int pins);

#endif 

