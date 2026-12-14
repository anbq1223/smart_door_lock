#ifndef __LCD_H
#define __LCD_H		
#include "main.h"
#include "Sys/sys.h"


/*
 * 函数名：LCD_Fill
 * 函数功能：填充矩形区域，不包含结束坐标所在的行和列
 * 函数参数：xsta：起始横坐标；ysta：起始纵坐标；xend：结束横坐标；yend：结束纵坐标；color：绘制颜色
 * 函数返回值：无
 * */
void LCD_Fill(uint16_t xsta,uint16_t ysta,uint16_t xend,uint16_t yend,uint16_t color);
/*
 * 函数名：LCD_DrawPoint
 * 函数功能：绘制一个像素点
 * 函数参数：x：起始横坐标；y：起始纵坐标；color：绘制颜色
 * 函数返回值：无
 * */
void LCD_DrawPoint(uint16_t x,uint16_t y,uint16_t color);
/*
 * 函数名：LCD_DrawLine
 * 函数功能：连接两个坐标点绘制直线
 * 函数参数：x1：起点横坐标；y1：起点纵坐标；x2：终点横坐标；y2：终点纵坐标；color：绘制颜色
 * 函数返回值：无
 * */
void LCD_DrawLine(uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,uint16_t color);
/*
 * 函数名：LCD_DrawRectangle
 * 函数功能：按对角坐标绘制矩形边框
 * 函数参数：x1：起点横坐标；y1：起点纵坐标；x2：终点横坐标；y2：终点纵坐标；color：绘制颜色
 * 函数返回值：无
 * */
void LCD_DrawRectangle(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,uint16_t color);
/*
 * 函数名：Draw_Circle
 * 函数功能：按圆心和半径绘制圆周
 * 函数参数：x0：圆心横坐标；y0：圆心纵坐标；r：半径；color：绘制颜色
 * 函数返回值：无
 * */
void Draw_Circle(uint16_t x0,uint16_t y0,uint8_t r,uint16_t color);

/*
 * 函数名：LCD_ShowChinese
 * 函数功能：按指定字号显示双字节编码的汉字串
 * 函数参数：x：起始横坐标；y：起始纵坐标；s：汉字编码地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChinese(uint16_t x,uint16_t y,uint8_t *s,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：LCD_ShowChinese12x12
 * 函数功能：显示单个 12x12 点阵汉字
 * 函数参数：x：起始横坐标；y：起始纵坐标；s：汉字编码地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChinese12x12(uint16_t x,uint16_t y,uint8_t *s,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：LCD_ShowChinese16x16
 * 函数功能：显示单个 16x16 点阵汉字
 * 函数参数：x：起始横坐标；y：起始纵坐标；s：汉字编码地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChinese16x16(uint16_t x,uint16_t y,uint8_t *s,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：LCD_ShowChinese24x24
 * 函数功能：显示单个 24x24 点阵汉字
 * 函数参数：x：起始横坐标；y：起始纵坐标；s：汉字编码地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChinese24x24(uint16_t x,uint16_t y,uint8_t *s,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：LCD_ShowChinese32x32
 * 函数功能：显示单个 32x32 点阵汉字
 * 函数参数：x：起始横坐标；y：起始纵坐标；s：汉字编码地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChinese32x32(uint16_t x,uint16_t y,uint8_t *s,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);

/*
 * 函数名：LCD_ShowChar
 * 函数功能：显示单个 ASCII 字符
 * 函数参数：x：起始横坐标；y：起始纵坐标；num：ASCII 字符码；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowChar(uint16_t x,uint16_t y,uint8_t num,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：LCD_ShowString
 * 函数功能：显示以空字符结尾的 ASCII 字符串
 * 函数参数：x：起始横坐标；y：起始纵坐标；p：字符串地址；fc：前景色；bc：背景色；sizey：字高；mode：显示模式，0 为覆盖，非零为叠加
 * 函数返回值：无
 * */
void LCD_ShowString(uint16_t x,uint16_t y,const uint8_t *p,uint16_t fc,uint16_t bc,uint8_t sizey,uint8_t mode);
/*
 * 函数名：mypow
 * 函数功能：计算整数幂
 * 函数参数：m：底数；n：指数
 * 函数返回值：m 的 n 次方
 * */
uint32_t mypow(uint8_t m,uint8_t n);
/*
 * 函数名：LCD_ShowIntNum
 * 函数功能：按指定位数显示无符号整数
 * 函数参数：x：起始横坐标；y：起始纵坐标；num：待显示数值；len：显示位数；fc：前景色；bc：背景色；sizey：字高
 * 函数返回值：无
 * */
void LCD_ShowIntNum(uint16_t x,uint16_t y,uint16_t num,uint8_t len,uint16_t fc,uint16_t bc,uint8_t sizey);
/*
 * 函数名：LCD_ShowFloatNum1
 * 函数功能：显示保留两位小数的数值
 * 函数参数：x：起始横坐标；y：起始纵坐标；num：待显示数值；len：显示位数；fc：前景色；bc：背景色；sizey：字高
 * 函数返回值：无
 * */
void LCD_ShowFloatNum1(uint16_t x,uint16_t y,float num,uint8_t len,uint16_t fc,uint16_t bc,uint8_t sizey);

/*
 * 函数名：LCD_ShowPicture
 * 函数功能：在指定位置显示彩色位图
 * 函数参数：x：起始横坐标；y：起始纵坐标；length：图片横向像素数；width：图片纵向像素数；pic：图片数据
 * 函数返回值：无
 * */
void LCD_ShowPicture(uint16_t x,uint16_t y,uint16_t length,uint16_t width,const uint8_t pic[]);


//画笔颜色
#define WHITE         	 0xFFFF
#define BLACK         	 0x0000	  
#define BLUE           	 0x001F  
#define BRED             0XF81F
#define GRED 			       0XFFE0
#define GBLUE			       0X07FF
#define RED           	 0xF800
#define MAGENTA       	 0xF81F
#define GREEN         	 0x07E0
#define CYAN          	 0x7FFF
#define YELLOW        	 0xFFE0
#define BROWN 			     0XBC40 //棕色
#define BRRED 			     0XFC07 //棕红色
#define GRAY  			     0X8430 //灰色
#define DARKBLUE      	 0X01CF	//深蓝色
#define LIGHTBLUE      	 0X7D7C	//浅蓝色  
#define GRAYBLUE       	 0X5458 //灰蓝色
#define LIGHTGREEN     	 0X841F //浅绿色
#define LGRAY 			     0XC618 //浅灰色(PANNEL),窗体背景色
#define LGRAYBLUE        0XA651 //浅灰蓝色(中间层颜色)
#define LBBLUE           0X2B12 //浅棕蓝色(选择条目的反色)

#endif





