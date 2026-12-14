#include "uart.h"


UART_HandleTypeDef debugUart;


/*
 * 函数名：uart_init
 * 函数功能：初始化调试串口 USART1 及其中断
 * 函数参数：无
 * 函数返回值：无
 * */
void uart_init(void)
{
	// 1. UART1外设控制器时钟源的使能
	__HAL_RCC_USART1_CLK_ENABLE();
	
	// 2. UART1串口的使能，8N1, 115200
	debugUart.Instance = USART1;
	debugUart.Init.BaudRate = 115200;
	debugUart.Init.WordLength = UART_WORDLENGTH_8B;
	debugUart.Init.StopBits = UART_STOPBITS_1;
	debugUart.Init.Parity = UART_PARITY_NONE;
	debugUart.Init.Mode = UART_MODE_TX_RX;
	debugUart.Init.HwFlowCtl = UART_HWCONTROL_NONE ;
	debugUart.Init.OverSampling = UART_OVERSAMPLING_16;
	
	HAL_UART_Init(&debugUart);
	
	// 3. 使能GPIOA外设控制器时钟源
	__HAL_RCC_GPIOA_CLK_ENABLE();
	
	// 4. 配置PA9和PA10引脚为串口的复用的功能
	GPIO_InitTypeDef  uartGpioInit;
	
	uartGpioInit.Pin = GPIO_PIN_9;
	uartGpioInit.Mode = GPIO_MODE_AF_PP;
	uartGpioInit.Pull = GPIO_NOPULL;
	uartGpioInit.Speed = GPIO_SPEED_FREQ_HIGH;
	HAL_GPIO_Init(GPIOA, &uartGpioInit);

	uartGpioInit.Pin = GPIO_PIN_10;
	uartGpioInit.Mode = GPIO_MODE_AF_INPUT;
	uartGpioInit.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(GPIOA, &uartGpioInit);
	
	// 5. 串口1的中断的初始化
	HAL_NVIC_EnableIRQ(USART1_IRQn);
	HAL_NVIC_SetPriority(USART1_IRQn, 0, 0);
	
}

/*
 * 函数名：uart_send_str
 * 函数功能：经调试串口阻塞发送字符串
 * 函数参数：str：待发送的字符串
 * 函数返回值：无
 * */
void uart_send_str(const char *str)
{
	// HAL_UART_Transmit(&debugUart, (uint8_t *)str, strlen(str), 100);
	
	while(*str)
	{
		HAL_UART_Transmit(&debugUart, (uint8_t *)str, 1, 100);
		if (*str == '\n')
		{
			char ch = '\r';
			HAL_UART_Transmit(&debugUart, (uint8_t *)&ch, 1, 100);
		}
		str++;
	}
	
}

// uart接收不定长的字符串
char uartRecvBuffer[128] = {0};  // 接收字符串存储的缓冲区
/*
 * 函数名：uart_recv_str
 * 函数功能：阻塞接收一行字符串并去掉行尾换行符
 * 函数参数：无
 * 函数返回值：接收缓冲区首地址，下次接收时内容会更新
 * */
char *uart_recv_str(void)
{
	int i;
	for (i = 0; i < 127; i++)
	{
		HAL_UART_Receive(&debugUart, (uint8_t *)&uartRecvBuffer[i], 1, HAL_MAX_DELAY);
		
		if (uartRecvBuffer[i] == '\n')  // enter键是\r\n
		{
			break;
		}
	}
	
	if (i > 0 && uartRecvBuffer[i - 1] == '\r') --i;
	uartRecvBuffer[i] = '\0';
	
	return uartRecvBuffer;
}

/*
	要想在stm32工程中使用printf函数，
	必须重写fputc函数，在fputc函数中，
	调用串口发送的函数，使printf函数
	通过串口打印信息。
*/
#include <stdio.h>

/*
 * 函数名：fputc
 * 函数功能：将标准输出字符重定向到调试串口
 * 函数参数：ch：输出字符；f：标准输出流
 * 函数返回值：传入的字符值
 * */
int fputc(int ch, FILE *f)
{
	HAL_UART_Transmit(&debugUart, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
	return ch;
}


/*
 * 函数名：HAL_UART_TxCpltCallback
 * 函数功能：处理 HAL 串口发送完成通知，不在中断中打印
 * 函数参数：huart：串口句柄
 * 函数返回值：无
 * */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
	(void)huart;
}


uint8_t uartRecvComplateFlag = 0;
char uartBuffer[100];
uint8_t uartRecvByte;
uint16_t bufIndex = 0;
/*
 * 函数名：HAL_UART_RxCpltCallback
 * 函数功能：缓存调试串口接收的字符并重新启动单字节接收
 * 函数参数：huart：串口句柄
 * 函数返回值：无
 * */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
	
	
	if (huart != &debugUart) return;
	if (bufIndex >= sizeof(uartBuffer) - 1U || uartRecvByte == '\n')
	{
		if (bufIndex && uartBuffer[bufIndex - 1U] == '\r') --bufIndex;
		uartBuffer[bufIndex] = '\0';
		bufIndex = 0U;
		uartRecvComplateFlag = 1; // 将接受完成的标志位置1
	}
	else 
	{
		uartBuffer[bufIndex] = uartRecvByte; // 将接收的数据存到数组的缓冲区中
		bufIndex++;
	}
	
	HAL_UART_Receive_IT(&debugUart, &uartRecvByte, 1);
}







