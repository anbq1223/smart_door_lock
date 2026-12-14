#include "servo.h"
#include "servo_motor.h"

#define SERVO_PERIOD_US     20000U
#define SERVO_PULSES        40U
#define SERVO_TIMEOUT_MS    (SERVO_PULSES * (SERVO_PERIOD_US / 1000U) + 100U)
#define SERVO_AUTO_LOCK_MS  5000U

typedef enum { SERVO_OFF, SERVO_CLOSED, SERVO_OPENING, SERVO_OPEN, SERVO_CLOSING } ServoState;
static TIM_HandleTypeDef htim8;
static ServoMotor_t doorServo;
static ServoState state;
static volatile uint8_t pin_high;
static uint8_t close_pending;
static uint32_t unlock_tick, motion_tick;

/*
 * 函数名：servo_pin
 * 函数功能：切换 PC6 的普通输出和定时器复用输出模式
 * 函数参数：mode：GPIO 输出模式
 * 函数返回值：无
 * */
static void servo_pin(uint32_t mode)
{
    GPIO_InitTypeDef pin = {0};
    pin.Pin = GPIO_PIN_6;
    pin.Mode = mode;
    pin.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_6, GPIO_PIN_RESET);
    HAL_GPIO_Init(GPIOC, &pin);
}

/*
 * 函数名：servo_stop
 * 函数功能：禁止比较中断，停止 PWM 并保持 PC6 为低电平
 * 函数参数：无
 * 函数返回值：无
 * */
static void servo_stop(void)
{
    __HAL_TIM_DISABLE_IT(&htim8, TIM_IT_CC1);
    servo_pin(GPIO_MODE_OUTPUT_PP);
    HAL_TIM_PWM_Stop(&htim8, TIM_CHANNEL_1);
}

/*
 * 函数名：TIM8_CC_IRQHandler
 * 函数功能：在 PWM2 上升沿确认 PC6 出现高电平，脉冲计数和停止由硬件完成
 * 函数参数：无
 * 函数返回值：无
 * */
void TIM8_CC_IRQHandler(void)
{
    if (__HAL_TIM_GET_FLAG(&htim8, TIM_FLAG_CC1) == RESET) return;
    __HAL_TIM_CLEAR_FLAG(&htim8, TIM_FLAG_CC1);
    if (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) == GPIO_PIN_SET)
    {
        pin_high = 1U;
        __HAL_TIM_DISABLE_IT(&htim8, TIM_IT_CC1);
    }
}

/*
 * 函数名：servo_move
 * 函数功能：装载动作对应的脉宽并启动一组有限的 PWM 脉冲
 * 函数参数：motion：开锁或关锁动作
 * 函数返回值：无
 * */
static void servo_move(ServoState motion)
{
    servo_stop();
    if (motion == SERVO_OPENING) ServoMotor_Unlock(&doorServo);
    else ServoMotor_Lock(&doorServo);

    /* UG 同步装载 CCR1 和重复计数器。第 40 次溢出时硬件清 CEN，CNT=0 输出低。 */
    TIM8->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&htim8, TIM_FLAG_CC1 | TIM_FLAG_UPDATE);
    HAL_NVIC_ClearPendingIRQ(TIM8_CC_IRQn);
    pin_high = 0U;
    motion_tick = HAL_GetTick();
    state = motion;
    servo_pin(GPIO_MODE_AF_PP);
    __HAL_TIM_ENABLE_IT(&htim8, TIM_IT_CC1);
    if (HAL_TIM_PWM_Start(&htim8, TIM_CHANNEL_1) != HAL_OK)
    {
        servo_stop();
        state = SERVO_OFF;
    }
}

/*
 * 函数名：servo_init
 * 函数功能：配置 PC6 的 TIM8 通道 1 并执行上电关锁
 * 函数参数：无
 * 函数返回值：无
 * */
void servo_init(void)
{
    TIM_OC_InitTypeDef oc = {0};
    __HAL_RCC_TIM8_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    state = SERVO_OFF;
    close_pending = 0U;
    servo_pin(GPIO_MODE_OUTPUT_PP);
    htim8.Instance = TIM8;
    htim8.Init.Prescaler = 72U - 1U;
    htim8.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim8.Init.Period = SERVO_PERIOD_US - 1U;
    htim8.Init.RepetitionCounter = SERVO_PULSES - 1U;
    htim8.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim8.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(&htim8) != HAL_OK) return;
    TIM8->CR1 |= TIM_CR1_OPM;
    oc.OCMode = TIM_OCMODE_PWM2;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&htim8, &oc, TIM_CHANNEL_1) != HAL_OK) return;
    ServoMotor_Init(&doorServo, &htim8, TIM_CHANNEL_1);
    HAL_NVIC_SetPriority(TIM8_CC_IRQn, 2U, 0U);
    HAL_NVIC_EnableIRQ(TIM8_CC_IRQn);
    servo_move(SERVO_CLOSING);
}

/*
 * 函数名：servo_unlock
 * 函数功能：在关锁动作完成后启动开锁并记录起始时间
 * 函数参数：无
 * 函数返回值：无
 * */
void servo_unlock(void)
{
    if (state != SERVO_CLOSED) return;
    unlock_tick = HAL_GetTick();
    close_pending = 1U;
    servo_move(SERVO_OPENING);
}

/*
 * 函数名：servo_lock
 * 函数功能：在开锁过程中或开锁后启动关锁
 * 函数参数：无
 * 函数返回值：无
 * */
void servo_lock(void)
{
    if (close_pending) {
        close_pending = 0U;
        servo_move(SERVO_CLOSING);
    }
}

/*
 * 函数名：servo_service
 * 函数功能：动作超时强制停机，正常开锁五秒后自动关锁
 * 函数参数：无
 * 函数返回值：无
 * */
void servo_service(void)
{
    if (state == SERVO_OPENING || state == SERVO_CLOSING)
    {
        if ((TIM8->CR1 & TIM_CR1_CEN) == 0U)
        {
            uint8_t valid = pin_high && __HAL_TIM_GET_FLAG(&htim8, TIM_FLAG_UPDATE) != RESET &&
                            HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) == GPIO_PIN_RESET;
            servo_stop();
            if (!valid) state = SERVO_OFF;
            else state = state == SERVO_OPENING ? SERVO_OPEN : SERVO_CLOSED;
        }
        else if ((uint32_t)(HAL_GetTick() - motion_tick) >= SERVO_TIMEOUT_MS)
        {
            servo_stop();
            state = SERVO_OFF;
        }
    }
    /* 即使开锁过程中信号异常，也不能漏掉一次关锁尝试。 */
    if (close_pending && (uint32_t)(HAL_GetTick() - unlock_tick) >= SERVO_AUTO_LOCK_MS)
        servo_lock();
}

/*
 * 函数名：servo_is_closing
 * 函数功能：查询是否正在发送关锁脉冲
 * 函数参数：无
 * 函数返回值：正在关锁返回 1，其他状态返回 0
 * */
uint8_t servo_is_closing(void)
{
    return state == SERVO_CLOSING;
}

/*
 * 函数名：servo_fault
 * 函数功能：检查初始化、脉冲输出或动作计时是否异常
 * 函数参数：无
 * 函数返回值：异常返回 1，正常返回 0
 * */
uint8_t servo_fault(void)
{
    return state == SERVO_OFF;
}

/*
 * 函数名：servo_is_locked
 * 函数功能：查询关锁脉冲是否已发送完毕，不检测机械位置
 * 函数参数：无
 * 函数返回值：1 表示关锁输出完成，0 表示其他状态
 * */
uint8_t servo_is_locked(void)
{
    return state == SERVO_CLOSED;
}
