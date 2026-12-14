#ifndef __LCD_CONTROL_H__
#define __LCD_CONTROL_H__

#include "LCD/lcd.h"
#include "LCD/lcd_init.h"



/*
 * 函数名：kaiji
 * 函数功能：启动居中开机图显示，完整显示三秒后进入待机页
 * 函数参数：无
 * 函数返回值：无
 * */
void kaiji(void);
/*
 * 函数名：LCD_BootActive
 * 函数功能：判断开机画面是否尚未切换到待机界面
 * 函数参数：无
 * 函数返回值：开机显示中返回 1，否则返回 0
 * */
uint8_t LCD_BootActive(void);
/*
 * 函数名：clear
 * 函数功能：用白色清空显示区域
 * 函数参数：无
 * 函数返回值：无
 * */
void clear(void);

/*
 * 函数名：moren
 * 函数功能：显示待机界面
 * 函数参数：无
 * 函数返回值：无
 * */
void moren(void);

/* 密码界面状态：由密码/门锁逻辑判断后传给显示层 */
typedef enum
{
    LCD_PASS_INPUT = 0,   /* 正在输入密码 */
    LCD_PASS_SUCCESS,     /* 密码正确，显示开锁状态 */
    LCD_PASS_ERROR,       /* 本次密码错误 */
    LCD_PASS_LOCKED,      /* 错误次数达到锁定阈值 */
    LCD_PASS_INVALID,
    LCD_PASS_LENGTH,
    LCD_PASS_STORAGE
} LCD_PassState_t;

typedef enum
{
    LCD_PASS_PROMPT_CHANGE_OLD = 0,
    LCD_PASS_PROMPT_CHANGE_NEW,
    LCD_PASS_PROMPT_CHANGED,
    LCD_PASS_FACE_ADD, LCD_PASS_FACE_DELETE,
    LCD_PASS_FINGER_ADD, LCD_PASS_FINGER_DELETE,
    LCD_PASS_CARD_ADD, LCD_PASS_CARD_DELETE
} LCD_PassPrompt_t;

typedef enum {
    LCD_CARD_CHECK, LCD_CARD_WAIT, LCD_CARD_REMOVE, LCD_CARD_OK, LCD_CARD_SAVED, LCD_CARD_UNKNOWN,
    LCD_CARD_DUPLICATE, LCD_CARD_FULL, LCD_CARD_ERROR, LCD_CARD_TIMEOUT, LCD_CARD_OFFLINE
} LCD_CardState_t;

/*
 * 函数名：LCD_CardStatus_Update
 * 函数功能：显示门禁卡验证及管理提示
 * 函数参数：status：刷卡状态；deleting：非零表示删卡
 * 函数返回值：无
 * */
void LCD_CardStatus_Update(LCD_CardState_t status, uint8_t deleting);

typedef enum
{
    LCD_FACE_RETRY, LCD_FACE_OK, LCD_FACE_ADD, LCD_FACE_DELETE,
    LCD_FACE_VERIFY, LCD_FACE_ADDED, LCD_FACE_DELETED, LCD_FACE_TIMEOUT,
    LCD_FACE_COMM, LCD_FACE_INVALID, LCD_FACE_EMPTY, LCD_FACE_DUPLICATE,
    LCD_FACE_MISS, LCD_FACE_HOLD, LCD_FACE_WAIT, LCD_FACE_ONLINE, LCD_FACE_BUSY, LCD_FACE_FAILED
} LCD_FaceState_t;

/*
 * 函数名：pass_in
 * 函数功能：显示密码输入界面
 * 函数参数：无
 * 函数返回值：无
 * */
void pass_in(void);
/*
 * 函数名：LCD_PassPrompt_Update
 * 函数功能：切换修改密码流程的操作提示
 * 函数参数：prompt：密码操作阶段
 * 函数返回值：无
 * */
void LCD_PassPrompt_Update(LCD_PassPrompt_t prompt);
/*
 * 函数名：LCD_BioStatus_Update
 * 函数功能：显示人脸识别或管理状态
 * 函数参数：status：人脸识别或管理状态
 * 函数返回值：无
 * */
void LCD_BioStatus_Update(LCD_FaceState_t status);
/*
 * 函数名：LCD_FingerprintResult_Update
 * 函数功能：显示指纹验证结果
 * 函数参数：status：0 未匹配，1 成功，2 识别中
 * 函数返回值：无
 * */
void LCD_FingerprintResult_Update(uint8_t status);
/*
 * 函数名：LCD_FingerprintAdmin_Update
 * 函数功能：显示指纹录入或删除进度及结果
 * 函数参数：deleting：非零表示删除，零表示录入；status：0 失败，1 成功，2 进行中
 * 函数返回值：无
 * */
void LCD_FingerprintAdmin_Update(uint8_t deleting, uint8_t status);
/*
 * 函数名：LCD_PassInput_Update
 * 函数功能：根据已输入位数刷新密码框中的星号
 * 函数参数：input_length：已输入的位数
 * 函数返回值：无
 * */
void LCD_PassInput_Update(uint8_t input_length);
/*
 * 函数名：LCD_PassResult_Update
 * 函数功能：更新密码验证结果提示
 * 函数参数：state：密码验证状态
 * 函数返回值：无
 * */
void LCD_PassResult_Update(LCD_PassState_t state);
/*
 * 函数名：LCD_PassCountdown_Update
 * 函数功能：以分和秒显示剩余锁定时间
 * 函数参数：seconds_left：剩余秒数
 * 函数返回值：无
 * */
void LCD_PassCountdown_Update(uint16_t seconds_left);
/*
 * 函数名：LCD_PassUI_Service
 * 函数功能：检查舵机故障并分批绘制变化的文字
 * 函数参数：无
 * 函数返回值：无
 * */
void LCD_PassUI_Service(void);




#endif
