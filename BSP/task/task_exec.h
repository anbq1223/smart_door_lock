#ifndef TASK_EXEC_H
#define TASK_EXEC_H
#include "task.h"

typedef enum { AUTH_PASSWORD, AUTH_FACE, AUTH_FINGER, AUTH_CARD } AuthSource;

/*
 * 函数名：app_init
 * 函数功能：初始化指纹、密码存储、门禁卡和天问语音串口
 * 函数参数：无
 * 函数返回值：无
 * */
void app_init(void);
/*
 * 函数名：app_register_tasks
 * 函数功能：按周期注册舵机、键盘、人脸、指纹、门禁卡、语音及屏幕刷新任务
 * 函数参数：无
 * 函数返回值：全部注册成功返回 1，否则返回 0
 * */
uint8_t app_register_tasks(void);
/*
 * 函数名：verification_allowed
 * 函数功能：检查锁状态及管理流程是否允许正常开锁验证
 * 函数参数：无
 * 函数返回值：允许验证返回 1，否则返回 0
 * */
uint8_t verification_allowed(void);
/*
 * 函数名：end_verification
 * 函数功能：使所有尚未完成的生物验证结果失效
 * 函数参数：无
 * 函数返回值：无
 * */
void end_verification(void);
/*
 * 函数名：grant_access
 * 函数功能：接受首次有效认证，驱动舵机并清除其他认证状态
 * 函数参数：source：验证通过的方式
 * 函数返回值：无
 * */
void grant_access(AuthSource source);

#endif
