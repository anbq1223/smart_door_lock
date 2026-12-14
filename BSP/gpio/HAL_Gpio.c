#include "gpio/HAL_Gpio.h"

/*
 * 函数名：hal_gpio_init
 * 函数功能：初始化指定端口的引脚模式及上下拉配置
 * 函数参数：GPIOx：端口地址；gpioInit：引脚配置
 * 函数返回值：无
 * */
void hal_gpio_init(gpio_t *GPIOx, gpioInit_t *gpioInit)
{
	int pinNum;  // GPIO引脚编号
	
	for (int i = 0; i < 16; i++)
	{
		if (gpioInit->pin & (0x1 << i))
		{
			pinNum = i;
			if (gpioInit->mode == GPIO_INPUT_MODE)
			{
				switch(pinNum / 8)
				{
					case 0:   // CRL
						GPIOx->CRL &= (~(0x3 << (pinNum % 8 * 4)));  
						GPIOx->CRL |= (gpioInit->mode << (pinNum % 8 * 4)); // 引脚模式
					
						GPIOx->CRL &= (~(0x3 << (pinNum % 8 * 4 + 2)));
						GPIOx->CRL |= (gpioInit->cnf << (pinNum % 8 * 4 + 2)); // 引脚配置
					
						if (gpioInit->pupd == GPIO_PULL_UP)
						{
							GPIOx->ODR |= (0x1 << pinNum);
						}
						else
						{
							GPIOx->ODR &= ~(0x1 << pinNum);
						}
						break;
					case 1:
						GPIOx->CRH &= (~(0x3 << (pinNum % 8 * 4)));  
						GPIOx->CRH |= (gpioInit->mode << (pinNum % 8 * 4)); // 引脚模式
					
						GPIOx->CRH &= (~(0x3 << (pinNum % 8 * 4 + 2)));
						GPIOx->CRH |= (gpioInit->cnf << (pinNum % 8 * 4 + 2)); // 引脚配置
					
					
						if (gpioInit->pupd == GPIO_PULL_UP)
						{
							GPIOx->ODR |= (0x1 << pinNum);
						}
						else
						{
							GPIOx->ODR &= ~(0x1 << pinNum);
						}
					
						break;  // CRH
				}
			}
		
			else 
			{
				switch(pinNum / 8)
				{
					case 0:   // CRL
						GPIOx->CRL &= (~(0x3 << (pinNum % 8 * 4)));  
						GPIOx->CRL |= (gpioInit->mode << (pinNum % 8 * 4)); // 引脚模式
					
						GPIOx->CRL &= (~(0x3 << (pinNum % 8 * 4 + 2)));
						GPIOx->CRL |= (gpioInit->cnf << (pinNum % 8 * 4 + 2)); // 引脚配置
					
					
						break;
					case 1:
						GPIOx->CRH &= (~(0x3 << (pinNum % 8 * 4)));  
						GPIOx->CRH |= (gpioInit->mode << (pinNum % 8 * 4)); // 引脚模式
					
						GPIOx->CRH &= (~(0x3 << (pinNum % 8 * 4 + 2)));
						GPIOx->CRH |= (gpioInit->cnf << (pinNum % 8 * 4 + 2)); // 引脚配置
					
					
					
						break;  // CRH
			}
		
		 }
	 }
	}
}

/*
 * 函数名：hal_gpio_writePin
 * 函数功能：设置选中引脚的输出电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码；pinVal：输出电平
 * 函数返回值：无
 * */
void hal_gpio_writePin(gpio_t *GPIOx, unsigned int pins, gpioStateVal_t pinVal)
{
	if (pinVal == GPIO_Reset)
	{
		GPIOx->BRR |= pins;
	}
	else 
	{
		GPIOx->BSRR |= pins;
	}
}

/*
 * 函数名：hal_gpio_readPin
 * 函数功能：读取选中引脚的输入电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码
 * 函数返回值：任一选中位为高时返回置位状态，否则返回复位状态
 * */
gpioStateVal_t hal_gpio_readPin(gpio_t *GPIOx, unsigned int pins)
{
	gpioStateVal_t retVal;
	
	if (GPIOx->IDR & pins)  // 判断GPIO引脚对应的位为0还是1
	{
		retVal = GPIO_Set;
	}
	else
	{
		retVal = GPIO_Reset;
	}
	return retVal;
}

/*
 * 函数名：hal_gpio_togglePin
 * 函数功能：翻转选中引脚的输出电平
 * 函数参数：GPIOx：端口地址；pins：引脚掩码
 * 函数返回值：无
 * */
void hal_gpio_togglePin(gpio_t *GPIOx, unsigned int pins)
{
	GPIOx->ODR ^= pins;
}
