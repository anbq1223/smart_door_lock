#ifndef KEYPAD_APP_H
#define KEYPAD_APP_H
#include <stdint.h>

/*
 * 函数名：keypad_init
 * 函数功能：初始化门锁密码存储并报告总线异常
 * 函数参数：无
 * 函数返回值：无
 * */
void keypad_init(void);
/*
 * 函数名：keypad_allows_verify
 * 函数功能：判断键盘是否处于可并行验证的状态
 * 函数参数：无
 * 函数返回值：允许并行验证返回 1，否则返回 0
 * */
uint8_t keypad_allows_verify(void);
/*
 * 函数名：keypad_password_active
 * 函数功能：检查当前是否需要保留密码页
 * 函数参数：无
 * 函数返回值：需要保留返回 1，否则返回 0
 * */
uint8_t keypad_password_active(void);
/*
 * 函数名：keypad_reset_after_unlock
 * 函数功能：开锁时清除按键和密码，等待自动关锁完成
 * 函数参数：无
 * 函数返回值：无
 * */
void keypad_reset_after_unlock(void);
/*
 * 函数名：bio_activity
 * 函数功能：记录生物识别或操作结果的显示起始时间
 * 函数参数：无
 * 函数返回值：无
 * */
void bio_activity(void);
/*
 * 函数名：App_Keypad_Service
 * 函数功能：推进密码写入、按键消抖、单双击判断及页面超时
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Keypad_Service(void);

#endif
