#ifndef __UART_CMD_H__
#define __UART_CMD_H__

#include "uart.h"
#include "../Led/led.h"

typedef struct {
	char *cmd_str;   // 串口的命令字符串
	uint32_t leds;   // 命令控制的哪个LED灯
	void (*cmd_control_func)(uint32_t leds);  // LED灯控制的函数
}cmd_t;

#define CMD_NUM  2

/*
 * 函数名：find_command
 * 函数功能：在命令表中查找输入字符串对应的命令
 * 函数参数：uartStr：输入命令字符串
 * 函数返回值：匹配项的地址，未找到时返回 NULL
 * */
cmd_t *find_command(const char *uartStr);


#endif 
