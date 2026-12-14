#include "task_exec.h"
#include "servo/servo.h"
#include "LCD/lcd_control.h"
#include "FM225/face_app.h"
#include "ZW83080/zw83080_app.h"
#include "Tm1650/keypad_app.h"
#include "Tianwen/tianwen.h"
#include "nfc/nfc_app.h"

/*
 * 函数名：app_init
 * 函数功能：初始化指纹、密码存储、门禁卡和天问语音串口
 * 函数参数：无
 * 函数返回值：无
 * */
void app_init(void)
{
    fingerprint_init();
    keypad_init();
    nfc_init();
    (void)Tianwen_Init(TIANWEN_BAUD_RATE);
}

/*
 * 函数名：verification_allowed
 * 函数功能：检查锁状态及管理流程是否允许正常开锁验证
 * 函数参数：无
 * 函数返回值：允许验证返回 1，否则返回 0
 * */
uint8_t verification_allowed(void)
{
    return !LCD_BootActive() && servo_is_locked() && keypad_allows_verify() &&
           !face_managing() && !fingerprint_managing() && !nfc_managing();
}

/*
 * 函数名：end_verification
 * 函数功能：使所有尚未完成的生物验证结果失效
 * 函数参数：无
 * 函数返回值：无
 * */
void end_verification(void)
{
    face_cancel_verify();
    fingerprint_cancel_verify();
}

/*
 * 函数名：grant_access
 * 函数功能：接受首次有效认证，驱动舵机并清除其他认证状态
 * 函数参数：source：验证通过的方式
 * 函数返回值：无
 * */
void grant_access(AuthSource source)
{
    if (!verification_allowed()) return;
    servo_unlock();
    end_verification();
    keypad_reset_after_unlock();
    if (servo_fault()) return;
    if (source == AUTH_PASSWORD) {
        LCD_PassResult_Update(LCD_PASS_SUCCESS);
        (void)Tianwen_Play(TIANWEN_UNLOCK);
    } else if (source == AUTH_CARD) {
        LCD_CardStatus_Update(LCD_CARD_OK, 0U);
        (void)Tianwen_Play(TIANWEN_UNLOCK);
    } else if (source == AUTH_FACE) {
        LCD_BioStatus_Update(LCD_FACE_OK);
        (void)Tianwen_Play(TIANWEN_FACE_SUCCESS);
    } else {
        LCD_FingerprintResult_Update(1U);
        (void)Tianwen_Play(TIANWEN_TOUCH_SUCCESS);
    }
}

/*
 * 函数名：app_register_tasks
 * 函数功能：按周期注册舵机、键盘、人脸、指纹、门禁卡、语音及屏幕刷新任务
 * 函数参数：无
 * 函数返回值：全部注册成功返回 1，否则返回 0
 * */
uint8_t app_register_tasks(void)
{
    return task_register("servo", NULL, servo_service, 10U) != 0xFFU &&
           task_register("keypad", NULL, App_Keypad_Service, 10U) != 0xFFU &&
           task_register("face", NULL, App_Face_Service, 5U) != 0xFFU &&
           task_register("fingerprint", NULL, App_Fingerprint_Service, 5U) != 0xFFU &&
           task_register("nfc", NULL, App_NFC_Service, 2U) != 0xFFU &&
           task_register("tianwen", NULL, Tianwen_Service, 5U) != 0xFFU &&
           task_register("lcd_service", NULL, LCD_PassUI_Service, 2U) != 0xFFU;
}
