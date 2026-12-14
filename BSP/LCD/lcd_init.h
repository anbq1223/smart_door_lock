#ifndef __LCD_INIT_H
#define __LCD_INIT_H

#include "Sys/sys.h"
#include "main.h"

#define USE_HORIZONTAL 0  //设置横屏或者竖屏显示 0或1为竖屏 2或3为横屏


#define LCD_W 240
#define LCD_H 240



//-----------------LCD端口定义---------------- 

#define LCD_SCLK_Clr() (GPIOA->BRR = GPIO_PIN_5)
#define LCD_SCLK_Set() (GPIOA->BSRR = GPIO_PIN_5)

#define LCD_MOSI_Clr() (GPIOA->BRR = GPIO_PIN_7)
#define LCD_MOSI_Set() (GPIOA->BSRR = GPIO_PIN_7)

#define LCD_RES_Clr()  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_4, GPIO_PIN_RESET)//RES
#define LCD_RES_Set()  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_4, GPIO_PIN_SET)

#define LCD_DC_Clr()   HAL_GPIO_WritePin(GPIOB,GPIO_PIN_7, GPIO_PIN_RESET)//DC
#define LCD_DC_Set()   HAL_GPIO_WritePin(GPIOB,GPIO_PIN_7, GPIO_PIN_SET)

#define LCD_BLK_Clr()  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_5, GPIO_PIN_RESET)//BLK
#define LCD_BLK_Set()  HAL_GPIO_WritePin(GPIOB,GPIO_PIN_5, GPIO_PIN_SET)




/*
 * 函数名：LCD_GPIO_Init
 * 函数功能：初始化液晶屏的通信引脚和控制引脚
 * 函数参数：无
 * 函数返回值：无
 * */
void LCD_GPIO_Init(void);
/*
 * 函数名：LCD_Writ_Bus
 * 函数功能：经软件串行总线向液晶屏发送一个字节
 * 函数参数：dat：待发送的数据
 * 函数返回值：无
 * */
void LCD_Writ_Bus(uint8_t dat);
/*
 * 函数名：LCD_WR_DATA8
 * 函数功能：向液晶屏写入八位数据
 * 函数参数：dat：待发送的数据
 * 函数返回值：无
 * */
void LCD_WR_DATA8(uint8_t dat);
/*
 * 函数名：LCD_WR_DATA
 * 函数功能：向液晶屏写入十六位数据
 * 函数参数：dat：待发送的数据
 * 函数返回值：无
 * */
void LCD_WR_DATA(uint16_t dat);
/*
 * 函数名：LCD_WR_REG
 * 函数功能：向液晶屏写入命令字节
 * 函数参数：dat：待发送的数据
 * 函数返回值：无
 * */
void LCD_WR_REG(uint8_t dat);
/*
 * 函数名：LCD_Address_Set
 * 函数功能：设置液晶屏写入窗口，包含结束坐标
 * 函数参数：x1：起点横坐标；y1：起点纵坐标；x2：终点横坐标；y2：终点纵坐标
 * 函数返回值：无
 * */
void LCD_Address_Set(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2);
/*
 * 函数名：LCD_Init
 * 函数功能：初始化液晶屏引脚并配置显示控制器
 * 函数参数：无
 * 函数返回值：无
 * */
void LCD_Init(void);
#endif




