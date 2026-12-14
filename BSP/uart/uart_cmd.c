#include "uart_cmd.h"

// 定义串口命令的结构体数组
cmd_t cmd_arr[CMD_NUM] = {
	[0] = {
		.cmd_str = "led0on",
		.leds = LED0,
		.cmd_control_func = led_turn_on, 
	},
	[1] = {
		.cmd_str = "led0off",
		.leds = LED0,
		.cmd_control_func = led_turn_off, 
	}
};

/*
 * 函数名：find_command
 * 函数功能：在命令表中查找输入字符串对应的命令
 * 函数参数：uartStr：输入命令字符串
 * 函数返回值：匹配项的地址，未找到时返回 NULL
 * */
cmd_t *find_command(const char *uartStr)
{
	for (int i = 0; i < CMD_NUM; i++)
	{
		if (!strcmp(cmd_arr[i].cmd_str, uartStr))
		{
			return &cmd_arr[i];
		}
	}
	
	return NULL;
}

