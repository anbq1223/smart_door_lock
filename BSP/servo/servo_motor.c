/* ============================================================================
 * 通用舵机模块实现（位置舵机，50Hz PWM）
 * ----------------------------------------------------------------------------
 * 依赖：STM32 HAL 库（stm32f1xx_hal.h），不需要任何其他 BSP 文件。
 * 前提：调用前 PWM 定时器必须配置为向上计数、PWM2、高电平有效
 *        计数频率 1MHz（1 个计数 = 1us）
 *        周期 20000（20ms = 50Hz）
 *       例如 PSC = 72-1，ARR = 20000-1，系统时钟 72MHz。
 * ========================================================================== */

#include "servo_motor.h"

/*
 * 函数名：servo_clampf
 * 函数功能：浮点数值限幅（角度标定范围保护用）
 * 函数参数：v：待限幅的值；lo：下限；hi：上限（须 ≥ lo）
 * 函数返回值：限幅后的值：低于 lo 返回 lo，高于 hi 返回 hi，否则原值
 * */
static float servo_clampf(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/*
 * 函数名：servo_clampu
 * 函数功能：无符号 16 位数值限幅（脉宽安全范围保护用）
 * 函数参数：v：待限幅的值；lo：下限；hi：上限（须 ≥ lo）
 * 函数返回值：限幅后的值
 * */
static uint16_t servo_clampu(uint16_t v, uint16_t lo, uint16_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/*
 * 函数名：servo_angle_to_pulse
 * 函数功能：按舵机两端标定值将角度线性换算为脉宽
 * 函数参数：m：舵机对象；angle：目标角度（度），自动限幅到标定角度范围
 * 函数返回值：目标脉宽，单位为微秒
 * */
static uint16_t servo_angle_to_pulse(const ServoMotor_t *m, float angle)
{
    float k = (angle - SERVO_MOTOR_ANGLE_MIN) /
              (SERVO_MOTOR_ANGLE_MAX - SERVO_MOTOR_ANGLE_MIN);
    float us = (float)m->pulse_at_min +
               k * ((float)m->pulse_at_max - (float)m->pulse_at_min);
    return (uint16_t)(us + 0.5f);
}

/*
 * 函数名：servo_write_pulse
 * 函数功能：限制脉宽并写入定时器比较寄存器
 * 函数参数：m：舵机对象；us：目标脉宽（微秒）
 * 函数返回值：无
 * */
static void servo_write_pulse(ServoMotor_t *m, uint16_t us)
{
    us = servo_clampu(us, SERVO_MOTOR_PULSE_LIMIT_MIN, SERVO_MOTOR_PULSE_LIMIT_MAX);
    /* PWM2 在周期末输出高电平，单次模式停在 CNT=0 时保持低电平。 */
    __HAL_TIM_SET_COMPARE(m->htim, m->channel, m->htim->Init.Period + 1U - us);
}

/*
 * 函数名：ServoMotor_Init
 * 函数功能：绑定定时器和通道，预置关锁脉宽，由调用者控制 PWM 启停
 * 函数参数：m：舵机对象；htim：定时器句柄，须配置为 50Hz 周期、1us 计数分辨率；channel：输出通道号（TIM_CHANNEL_1~4）
 * 函数返回值：无
 * */
void ServoMotor_Init(ServoMotor_t *m, TIM_HandleTypeDef *htim, uint32_t channel)
{
    if (m == NULL || htim == NULL) return;
    m->htim          = htim;
    m->channel       = channel;
    m->angle_lock    = SERVO_MOTOR_ANGLE_MIN;
    m->angle_unlock  = SERVO_MOTOR_ANGLE_MAX;
    m->pulse_at_min  = SERVO_MOTOR_PULSE_MIN;
    m->pulse_at_max  = SERVO_MOTOR_PULSE_MAX;
    m->current_angle = SERVO_MOTOR_ANGLE_MIN;
    m->locked        = 1U;
    servo_write_pulse(m, servo_angle_to_pulse(m, m->angle_lock));
}

/*
 * 函数名：ServoMotor_SetAngle
 * 函数功能：输出绝对角度（超出标定范围自动限幅），通用运动接口
 * 函数参数：m：舵机对象；angle：目标角度（度，0~180，自动限幅）
 * 函数返回值：无
 * */
void ServoMotor_SetAngle(ServoMotor_t *m, float angle)
{
    if (m == NULL || m->htim == NULL) return;
    angle = servo_clampf(angle, SERVO_MOTOR_ANGLE_MIN, SERVO_MOTOR_ANGLE_MAX);
    m->current_angle = angle;
    servo_write_pulse(m, servo_angle_to_pulse(m, angle));
}

/*
 * 函数名：ServoMotor_Lock
 * 函数功能：输出关锁角度（对象标定的 angle_lock）
 * 函数参数：m：舵机对象
 * 函数返回值：无
 * */
void ServoMotor_Lock(ServoMotor_t *m)
{
    if (m == NULL || m->htim == NULL) return;
    m->locked = 1U;
    ServoMotor_SetAngle(m, m->angle_lock);
}

/*
 * 函数名：ServoMotor_Unlock
 * 函数功能：输出开锁角度（对象标定的 angle_unlock）
 * 函数参数：m：舵机对象
 * 函数返回值：无
 * */
void ServoMotor_Unlock(ServoMotor_t *m)
{
    if (m == NULL || m->htim == NULL) return;
    m->locked = 0U;
    ServoMotor_SetAngle(m, m->angle_unlock);
}

/*
 * 函数名：ServoMotor_IsLocked
 * 函数功能：读取最近一次开关锁指令记录的目标状态
 * 函数参数：m：舵机对象
 * 函数返回值：1 表示关锁或对象为空，0 表示开锁
 * */
uint8_t ServoMotor_IsLocked(const ServoMotor_t *m)
{
    return (m != NULL) ? m->locked : 1U;
}
