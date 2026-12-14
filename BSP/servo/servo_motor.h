#ifndef __SERVO_MOTOR_H
#define __SERVO_MOTOR_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

/* ============================================================================
 * 通用舵机模块（位置舵机，50Hz PWM 控制）
 * ----------------------------------------------------------------------------
 * 配好向上计数、50Hz、1us 分辨率、高电平有效的 PWM2 通道，
 * 调用 ServoMotor_Init 绑定定时器通道即可使用。
 *
 * 典型用法：
 *   ServoMotor_t door;
 *   ServoMotor_Init(&door, &htim8, TIM_CHANNEL_1);   // 绑定定时器，预置关锁角度
 *   ServoMotor_Unlock(&door);                        // 装载开锁目标，启停见 servo_move
 *
 * 说明：开锁后的保持计时（例如“手指拿开 5 秒后回锁”）由业务层负责，
 *       本模块只负责角度输出。两层职责分离，避免出现双重计时源。
 * ========================================================================== */

/* ---------------------------- 可覆盖的默认参数 ---------------------------- */
#ifndef SERVO_MOTOR_ANGLE_MIN
#define SERVO_MOTOR_ANGLE_MIN        0.0f    /* 角度下限（度） */
#endif
#ifndef SERVO_MOTOR_ANGLE_MAX
#define SERVO_MOTOR_ANGLE_MAX        180.0f  /* 角度上限（度） */
#endif
#ifndef SERVO_MOTOR_PULSE_MIN
#define SERVO_MOTOR_PULSE_MIN        500     /* 角度下限对应的脉宽（us） */
#endif
#ifndef SERVO_MOTOR_PULSE_MAX
#define SERVO_MOTOR_PULSE_MAX        2500    /* 角度上限对应的脉宽（us） */
#endif
#ifndef SERVO_MOTOR_PULSE_LIMIT_MIN
#define SERVO_MOTOR_PULSE_LIMIT_MIN  400     /* 绝对限幅下限，保护舵机 */
#endif
#ifndef SERVO_MOTOR_PULSE_LIMIT_MAX
#define SERVO_MOTOR_PULSE_LIMIT_MAX  2600    /* 绝对限幅上限，保护舵机 */
#endif

/* ------------------------------- 对象定义 -------------------------------- */
typedef struct
{
    TIM_HandleTypeDef *htim;        /* PWM 定时器句柄 */
    uint32_t           channel;     /* PWM 通道 */

    float    angle_lock;            /* 关锁角度，默认 0 度 */
    float    angle_unlock;          /* 开锁角度，默认 180 度 */

    uint16_t pulse_at_min;          /* 角度下限对应脉宽 */
    uint16_t pulse_at_max;          /* 角度上限对应脉宽 */

    float    current_angle;         /* 当前角度，供其他模块读取 */
    uint8_t  locked;                /* 1 = 关锁位，0 = 开锁位 */
} ServoMotor_t;

/* ------------------------------- 接口函数 -------------------------------- */

/*
 * 函数名：ServoMotor_Init
 * 函数功能：绑定定时器和通道，预置关锁脉宽，由调用者控制 PWM 启停
 * 函数参数：m：舵机对象；htim：定时器句柄，须配置为 50Hz 周期、1us 计数分辨率；channel：输出通道号（TIM_CHANNEL_1~4）
 * 函数返回值：无
 * */
void    ServoMotor_Init(ServoMotor_t *m, TIM_HandleTypeDef *htim, uint32_t channel);

/*
 * 函数名：ServoMotor_SetAngle
 * 函数功能：输出绝对角度（超出标定范围自动限幅），通用运动接口
 * 函数参数：m：舵机对象；angle：目标角度（度，0~180，自动限幅）
 * 函数返回值：无
 * */
void    ServoMotor_SetAngle(ServoMotor_t *m, float angle);

/*
 * 函数名：ServoMotor_Lock
 * 函数功能：输出关锁角度（对象标定的 angle_lock）
 * 函数参数：m：舵机对象
 * 函数返回值：无
 * */
void    ServoMotor_Lock(ServoMotor_t *m);

/*
 * 函数名：ServoMotor_Unlock
 * 函数功能：输出开锁角度（对象标定的 angle_unlock）
 * 函数参数：m：舵机对象
 * 函数返回值：无
 * */
void    ServoMotor_Unlock(ServoMotor_t *m);

/*
 * 函数名：ServoMotor_IsLocked
 * 函数功能：读取最近一次开关锁指令记录的目标状态
 * 函数参数：m：舵机对象
 * 函数返回值：1 表示关锁或对象为空，0 表示开锁
 * */
uint8_t ServoMotor_IsLocked(const ServoMotor_t *m);

#ifdef __cplusplus
}
#endif

#endif /* __SERVO_MOTOR_H */
