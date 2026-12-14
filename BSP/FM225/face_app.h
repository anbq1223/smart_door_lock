#ifndef FACE_APP_H
#define FACE_APP_H
#include <stdint.h>

/*
 * 函数名：face_verify_once
 * 函数功能：响应一次 D 键按下，已有请求时不重复排队
 * 函数参数：无
 * 函数返回值：无
 * */
void face_verify_once(void);
/*
 * 函数名：face_manage
 * 函数功能：提交已通过密码授权的人脸管理请求
 * 函数参数：deleting：非零删除首条记录，零录入人脸
 * 函数返回值：无
 * */
void face_manage(uint8_t deleting);
/*
 * 函数名：face_cancel_verify
 * 函数功能：撤销待发验证或将已发送的验证标为仅收尾
 * 函数参数：无
 * 函数返回值：无
 * */
void face_cancel_verify(void);
/*
 * 函数名：face_managing
 * 函数功能：检查人脸管理请求是否已排队或正在执行
 * 函数参数：无
 * 函数返回值：有管理请求返回 1，否则返回 0
 * */
uint8_t face_managing(void);
/*
 * 函数名：face_verifying
 * 函数功能：检查是否存在可用于开锁的单次人脸验证
 * 函数参数：无
 * 函数返回值：正在验证返回 1，否则返回 0
 * */
uint8_t face_verifying(void);
/*
 * 函数名：App_Face_Service
 * 函数功能：仅在有请求时启动或推进一次人脸事务，丢弃已撤销的验证结果
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Face_Service(void);

#endif
