#ifndef __UART_H__
#define __UART_H__

#include <main.h>
#include <string.h>

extern UART_HandleTypeDef debugUart;
extern uint8_t uartRecvComplateFlag;
extern char uartBuffer[100];
extern uint8_t uartRecvByte;
extern uint16_t bufIndex;
/*
 * 函数名：uart_init
 * 函数功能：初始化调试串口 USART1 及其中断
 * 函数参数：无
 * 函数返回值：无
 * */
void uart_init(void);

/*
 * 函数名：uart_send_str
 * 函数功能：经调试串口阻塞发送字符串
 * 函数参数：str：待发送的字符串
 * 函数返回值：无
 * */
void uart_send_str(const char *str);


/*
 * 函数名：uart_recv_str
 * 函数功能：阻塞接收一行字符串并去掉行尾换行符
 * 函数参数：无
 * 函数返回值：接收缓冲区首地址，下次接收时内容会更新
 * */
char *uart_recv_str(void);

#endif 

