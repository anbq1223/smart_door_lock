#include "tm1650.h"
#include "Sys/delay.h"
#include <string.h>

/* I2C1 重映射：PB8 为 SCL，PB9 为 SDA。HAL 自动设置最低位读写标志。 */
#define TM1650_SCL GPIO_PIN_8
#define TM1650_SDA GPIO_PIN_9
#define TM1650_ADDR (0x24U << 1)
#define TM1650_KEY_SCAN_CONFIG 0x21U
#define TM1650_TIMEOUT_MS 3U
#define TM1650_RETRY_MS 250U
#define TM1650_ERROR_LIMIT 3U

static I2C_HandleTypeDef keypad_i2c;
static uint8_t tm1650_bus_mode;
static uint8_t read_errors;
static uint32_t offline_tick;

/*
 * 函数名：tm1650_release_bus
 * 函数功能：复位后释放总线，数据线被从机占用时最多补九个时钟并发送停止信号
 * 函数参数：无
 * 函数返回值：两根线均已释放返回 HAL_OK，否则返回 HAL_BUSY
 * */
static HAL_StatusTypeDef tm1650_release_bus(void)
{
    uint8_t i;
    delay_us(5U);
    if (!HAL_GPIO_ReadPin(GPIOB, TM1650_SCL)) return HAL_BUSY;
    for (i = 0U; i < 9U && !HAL_GPIO_ReadPin(GPIOB, TM1650_SDA); ++i) {
        HAL_GPIO_WritePin(GPIOB, TM1650_SCL, GPIO_PIN_RESET);
        delay_us(5U);
        HAL_GPIO_WritePin(GPIOB, TM1650_SCL, GPIO_PIN_SET);
        delay_us(5U);
        if (!HAL_GPIO_ReadPin(GPIOB, TM1650_SCL)) return HAL_BUSY;
    }
    if (!HAL_GPIO_ReadPin(GPIOB, TM1650_SDA)) return HAL_BUSY;

    /* 在使能 F1 的硬件 I2C 前让两根线依次完成低、高电平切换。 */
    HAL_GPIO_WritePin(GPIOB, TM1650_SDA, GPIO_PIN_RESET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, TM1650_SCL, GPIO_PIN_RESET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, TM1650_SCL, GPIO_PIN_SET);
    delay_us(5U);
    HAL_GPIO_WritePin(GPIOB, TM1650_SDA, GPIO_PIN_SET);
    delay_us(5U);
    return HAL_GPIO_ReadPin(GPIOB, TM1650_SCL) && HAL_GPIO_ReadPin(GPIOB, TM1650_SDA)
           ? HAL_OK : HAL_BUSY;
}

/*
 * 函数名：tm1650_bus_init
 * 函数功能：将 I2C1 重映射到 PB8/PB9，初始化为 100 kHz 的七位地址主机
 * 函数参数：无
 * 函数返回值：成功返回 HAL_OK，否则返回总线或初始化错误
 * */
static HAL_StatusTypeDef tm1650_bus_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();
    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();
    __HAL_AFIO_REMAP_I2C1_ENABLE();
    __HAL_AFIO_REMAP_SWJ_NONJTRST(); /* 保留 LCD 的 PB4 复位引脚。 */

    gpio.Pin = TM1650_SCL | TM1650_SDA;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_WritePin(GPIOB, gpio.Pin, GPIO_PIN_SET);
    HAL_GPIO_Init(GPIOB, &gpio);
    if (tm1650_release_bus() != HAL_OK) return HAL_BUSY;
    gpio.Mode = GPIO_MODE_AF_OD;
    HAL_GPIO_Init(GPIOB, &gpio);
    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();

    /* 重连时清除上一次超时留下的 HAL 锁和传输状态。 */
    memset(&keypad_i2c, 0, sizeof(keypad_i2c));
    keypad_i2c.Instance = I2C1;
    keypad_i2c.Init.ClockSpeed = 100000U;
    keypad_i2c.Init.DutyCycle = I2C_DUTYCYCLE_2;
    keypad_i2c.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    keypad_i2c.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    keypad_i2c.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    keypad_i2c.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    return HAL_I2C_Init(&keypad_i2c);
}

/*
 * 函数名：tm1650_read_key
 * 函数功能：直接读取单字节键码，忙时跳过本轮，避免 HAL 等待总线空闲
 * 函数参数：key：原始键码输出地址
 * 函数返回值：成功返回 HAL_OK，否则返回总线错误状态
 * */
static HAL_StatusTypeDef tm1650_read_key(uint8_t *key)
{
    if (__HAL_I2C_GET_FLAG(&keypad_i2c, I2C_FLAG_BUSY) != RESET) return HAL_BUSY;
    return HAL_I2C_Master_Receive(&keypad_i2c, TM1650_ADDR, key, 1U, TM1650_TIMEOUT_MS);
}

/*
 * 函数名：tm1650_probe
 * 函数功能：写入扫描配置并试读一次，收发均成功才将键盘标为在线
 * 函数参数：key：首次读取的原始键码输出地址
 * 函数返回值：成功返回 HAL_OK，否则返回总线错误状态
 * */
static HAL_StatusTypeDef tm1650_probe(uint8_t *key)
{
    uint8_t config = TM1650_KEY_SCAN_CONFIG;
    HAL_StatusTypeDef status = tm1650_bus_init();
    if (status == HAL_OK) {
        if (__HAL_I2C_GET_FLAG(&keypad_i2c, I2C_FLAG_BUSY) != RESET) status = HAL_BUSY;
        else status = HAL_I2C_Master_Transmit(&keypad_i2c, TM1650_ADDR, &config, 1U, TM1650_TIMEOUT_MS);
    }
    if (status == HAL_OK) {
        delay_us(20U); /* 等待上一次写操作的 STOP 离开总线。 */
        status = tm1650_read_key(key);
    }
    read_errors = 0U;
    tm1650_bus_mode = (status == HAL_OK);
    if (status != HAL_OK) offline_tick = HAL_GetTick();
    return status;
}

/*
 * 函数名：TM1650_Init
 * 函数功能：探测键盘总线并启用扫描
 * 函数参数：无
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef TM1650_Init(void)
{
    uint8_t probe;
    return tm1650_probe(&probe);
}

/*
 * 函数名：TM1650_ReadKeyRaw
 * 函数功能：读取原始键码，连续出错后按轮询节拍定期重新探测
 * 函数参数：key：原始键码输出地址
 * 函数返回值：成功返回 HAL_OK，否则返回相应的 HAL 错误状态
 * */
HAL_StatusTypeDef TM1650_ReadKeyRaw(uint8_t *key)
{
    HAL_StatusTypeDef status;
    if (key == NULL) return HAL_ERROR;
    if (!tm1650_bus_mode)
    {
        if ((uint32_t)(HAL_GetTick() - offline_tick) < TM1650_RETRY_MS) return HAL_BUSY;
        return tm1650_probe(key);
    }
    status = tm1650_read_key(key);
    if (status == HAL_OK) read_errors = 0U;
    else if (++read_errors >= TM1650_ERROR_LIMIT)
    {
        tm1650_bus_mode = 0U;
        offline_tick = HAL_GetTick();
    }
    return status;
}

/*
 * 函数名：TM1650_GetBusMode
 * 函数功能：查询键盘使用的总线
 * 函数参数：无
 * 函数返回值：0 表示未连接，1 表示 PB8/PB9 硬件 I2C1 已连接
 * */
uint8_t TM1650_GetBusMode(void)
{
    return tm1650_bus_mode;
}

/*
 * 函数名：TM1650_Read_KEY
 * 函数功能：读取原始按键值
 * 函数参数：无
 * 函数返回值：成功返回键码，读取失败返回 0
 * */
uint8_t TM1650_Read_KEY(void)
{
    uint8_t key; /* 保存读出的原始键码。 */
    return TM1650_ReadKeyRaw(&key) == HAL_OK ? key : 0U; /* 只在读取成功时返回键码。 */
}

/*
 * 函数名：TM1650_Gte_KEY
 * 函数功能：将按键值转换为行列编号
 * 函数参数：无
 * 函数返回值：十位为行号，个位为列号，均从 1 开始；无有效按键返回 0
 * */
uint32_t TM1650_Gte_KEY(void)
{
    uint8_t raw = TM1650_Read_KEY(); /* 获取 TM1650 原始键码。 */
    uint8_t row = (raw >> 3) & 7U; /* 取第 3 至第 5 位作为零起始行号。 */
    if ((raw & 0xC4U) != 0x44U || row >= 7U) return 0U; /* 标志位或行号无效时返回无按键。 */
    return 10U * (row + 1U) + (raw & 3U) + 1U; /* 返回行列编号均从一开始的按键编号。 */
}
