#ifndef TIANWEN_H
#define TIANWEN_H

#include "stm32f1xx_hal.h"

#define TIANWEN_BAUD_RATE 115200U
#define TIANWEN_GAP_MS    1600U  /* 可根据模块实际录音时长调整。 */

typedef enum
{
    TIANWEN_UNLOCK, /* 已开锁，欢迎回家 */
    TIANWEN_FACE_SUCCESS, /* 人脸识别成功 */
    TIANWEN_FACE_FAILED, /* 人脸识别失败 */
    TIANWEN_FACE_ADD_SUCCESS, /* 人脸添加成功 */
    TIANWEN_FACE_ADD_FAILED, /* 人脸添加失败 */
    TIANWEN_FACE_DELETE_SUCCESS, /* 人脸删除成功 */
    TIANWEN_FACE_DELETE_FAILED, /* 人脸删除失败 */
    TIANWEN_TOUCH_SUCCESS, /* 指纹识别成功 */
    TIANWEN_TOUCH_FAILED, /* 指纹识别失败 */
    TIANWEN_TOUCH_ADD_SUCCESS, /* 指纹添加成功 */
    TIANWEN_TOUCH_ADD_FAILED, /* 指纹添加失败 */
    TIANWEN_TOUCH_DELETE_SUCCESS, /* 指纹删除成功 */
    TIANWEN_TOUCH_DELETE_FAILED, /* 指纹删除失败 */
    TIANWEN_PROMPT_COUNT
} Tianwen_Prompt;

/*
 * 函数名：Tianwen_Init
 * 函数功能：配置天问 USART2，PA2 发送、PA3 接收，格式为 8N1
 * 函数参数：baud_rate：串口波特率
 * 函数返回值：串口初始化状态
 * */
HAL_StatusTypeDef Tianwen_Init(uint32_t baud_rate);

/*
 * 函数名：Tianwen_Play
 * 函数功能：提交播报请求，用最新结果替换尚未发送的提示
 * 函数参数：prompt：语音枚举值
 * 函数返回值：已提交返回 HAL_OK，参数错误或串口未就绪返回 HAL_ERROR
 * */
HAL_StatusTypeDef Tianwen_Play(Tianwen_Prompt prompt);

/*
 * 函数名：Tianwen_Service
 * 函数功能：按播报间隔启动一次中断发送，串口忙时留待下次轮询
 * 函数参数：无
 * 函数返回值：无
 * */
void Tianwen_Service(void);

/*
 * 函数名：Tianwen_ParseCommand
 * 函数功能：匹配不含回车换行的完整语音指令
 * 函数参数：command：以空字符结尾的指令文本
 * 函数返回值：匹配的枚举值，未匹配返回 TIANWEN_PROMPT_COUNT
 * */
Tianwen_Prompt Tianwen_ParseCommand(const char *command);

#endif
