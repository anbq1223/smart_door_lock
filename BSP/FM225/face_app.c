#include "face_app.h"
#include "door_lock.h"
#include "task/task_exec.h"
#include "Tm1650/keypad_app.h"
#include "LCD/lcd_control.h"
#include "Tianwen/tianwen.h"

static FaceAction action, queued_admin;
static uint8_t started, discard;

/*
 * 函数名：face_managing
 * 函数功能：检查人脸管理请求是否已排队或正在执行
 * 函数参数：无
 * 函数返回值：有管理请求返回 1，否则返回 0
 * */
uint8_t face_managing(void)
{
    return queued_admin != FACE_IDLE || action == FACE_ENROLL || action == FACE_DELETE_FIRST;
}

/*
 * 函数名：face_verifying
 * 函数功能：检查是否存在可用于开锁的单次人脸验证
 * 函数参数：无
 * 函数返回值：正在验证返回 1，否则返回 0
 * */
uint8_t face_verifying(void)
{
    return action == FACE_VERIFY && !discard;
}

/*
 * 函数名：face_cancel_verify
 * 函数功能：撤销待发验证或将已发送的验证标为仅收尾
 * 函数参数：无
 * 函数返回值：无
 * */
void face_cancel_verify(void)
{
    if (action != FACE_VERIFY) return;
    /* 模组应答没有事务序号，等旧请求收尾才能复用串口。 */
    if (started) discard = 1U;
    else action = FACE_IDLE;
}

/*
 * 函数名：face_verify_once
 * 函数功能：响应一次 D 键按下，已有请求时不重复排队
 * 函数参数：无
 * 函数返回值：无
 * */
void face_verify_once(void)
{
    if (!verification_allowed()) return;
    if (discard && !keypad_password_active()) {
        bio_activity();
        LCD_BioStatus_Update(LCD_FACE_BUSY);
    }
    if (action != FACE_IDLE) return;
    action = FACE_VERIFY;
    if (!keypad_password_active()) LCD_BioStatus_Update(LCD_FACE_VERIFY);
}

/*
 * 函数名：face_manage
 * 函数功能：提交已通过密码授权的人脸管理请求
 * 函数参数：deleting：非零删除首条记录，零录入人脸
 * 函数返回值：无
 * */
void face_manage(uint8_t deleting)
{
    queued_admin = deleting ? FACE_DELETE_FIRST : FACE_ENROLL;
    LCD_BioStatus_Update(LCD_FACE_WAIT);
}

/*
 * 函数名：face_message
 * 函数功能：将人脸模组结果转换为中文提示状态
 * 函数参数：result：模组结果；request：本次操作
 * 函数返回值：对应的液晶屏提示状态
 * */
static LCD_FaceState_t face_message(DoorLock_Result result, FaceAction request)
{
    switch (result) {
    case DOOR_LOCK_OK: return request == FACE_ENROLL ? LCD_FACE_ADDED : LCD_FACE_DELETED;
    case DOOR_LOCK_REPLY_TIMEOUT: return LCD_FACE_TIMEOUT;
    case DOOR_LOCK_COMM_ERROR: return LCD_FACE_COMM;
    case DOOR_LOCK_MODULE_BUSY: return LCD_FACE_BUSY;
    case DOOR_LOCK_INVALID_REPLY: return LCD_FACE_INVALID;
    case DOOR_LOCK_NO_USERS: return LCD_FACE_EMPTY;
    case DOOR_LOCK_FACE_ALREADY_ENROLLED: return LCD_FACE_DUPLICATE;
    case DOOR_LOCK_USER_NOT_FOUND: return LCD_FACE_MISS;
    case DOOR_LOCK_CAPTURE_TIMEOUT: return LCD_FACE_RETRY;
    default: return LCD_FACE_FAILED;
    }
}

/*
 * 函数名：App_Face_Service
 * 函数功能：仅在有请求时启动或推进一次人脸事务，丢弃已撤销的验证结果
 * 函数参数：无
 * 函数返回值：无
 * */
void App_Face_Service(void)
{
    DoorLock_Result result;
    FaceAction request;
    if (action == FACE_IDLE) {
        if (queued_admin == FACE_IDLE) return;
        action = queued_admin;
        queued_admin = FACE_IDLE;
    }
    if (!started) {
        result = DoorLock_Start(action);
        if (result == DOOR_LOCK_NOT_READY) return;
        started = result == DOOR_LOCK_PENDING;
        if (started && action != FACE_VERIFY)
            LCD_BioStatus_Update(action == FACE_ENROLL ? LCD_FACE_ADD : LCD_FACE_DELETE);
    } else {
        result = DoorLock_Poll();
    }
    if (result == DOOR_LOCK_PENDING) return;
    request = action;
    action = FACE_IDLE;
    started = 0U;
    if (discard) {
        discard = 0U;
        return;
    }
    if (request == FACE_VERIFY) {
        if (result == DOOR_LOCK_OK) {
            grant_access(AUTH_FACE);
            return;
        }
        if (keypad_password_active()) return;
        (void)Tianwen_Play(TIANWEN_FACE_FAILED);
    } else if (request == FACE_ENROLL) {
        (void)Tianwen_Play(result == DOOR_LOCK_OK ? TIANWEN_FACE_ADD_SUCCESS : TIANWEN_FACE_ADD_FAILED);
    } else if (request == FACE_DELETE_FIRST) {
        (void)Tianwen_Play(result == DOOR_LOCK_OK ? TIANWEN_FACE_DELETE_SUCCESS : TIANWEN_FACE_DELETE_FAILED);
    }
    bio_activity();
    LCD_BioStatus_Update(face_message(result, request));
}
